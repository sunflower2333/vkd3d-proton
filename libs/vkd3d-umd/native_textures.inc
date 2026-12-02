/* SPDX-License-Identifier: LGPL-2.1-or-later */
void native_texture_srv(Context *ctx, const D3D12DDIARG_CREATE_SHADER_RESOURCE_VIEW_0002 *args,
        D3D12DDI_CPU_DESCRIPTOR_HANDLE destination) {
    NativeHeapOperation op(ctx);
    if (!sampler_operation_live(op)) { error(ctx, DXGI_ERROR_DEVICE_REMOVED); return; }
    const auto desc = *args;
    if (desc.Shader4ComponentMapping != 5768 || !desc.Tex2D.MipLevels || !desc.Tex2D.ArraySize || desc.Tex2D.PlaneSlice ||
            desc.Tex2D.ResourceMinLODClamp != 0 ||
            !vkdu_texture_sample_format(desc.Format)) {
        error(ctx, E_INVALIDARG); return;
    }
    vkdu_object *texture = nullptr, *heap_value = nullptr;
    uint32_t index = 0;
    const bool null_view = !desc.hDrvResource.pDrvPrivate;
    AcquireSRWLockShared(&ctx->resources_lock);
    auto *resource = find_resource(ctx, desc.hDrvResource.pDrvPrivate);
    auto *heap = find_heap(ctx, destination.ptr, false, &index);
    if (heap &&
            heap->descriptor_type == D3D12DDI_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV &&
            (null_view || (resource && resource->kind == VKDU_TEXTURE2D && vkdu_object_retain(resource->backend)))) {
        if (!null_view) texture = resource->backend;
        if (vkdu_object_retain(heap->backend)) heap_value = heap->backend;
    }
    ReleaseSRWLockShared(&ctx->resources_lock);
    HRESULT hr = E_INVALIDARG;
    {
        NativeBackendCall call(ctx);
        if (heap_value && (null_view ||
                (texture && vkdu_texture_view_compatible(vkdu_texture2d_format(texture), desc.Format))))
            hr = vkdu_texture2d_srv_range(heap_value, index, texture, desc.Format,
                    desc.Tex2D.MostDetailedMip, desc.Tex2D.MipLevels, desc.Tex2D.FirstArraySlice, desc.Tex2D.ArraySize);
        vkdu_object_destroy(texture); vkdu_object_destroy(heap_value);
    }
    if (!sampler_operation_live(op)) hr = DXGI_ERROR_DEVICE_REMOVED;
    error(ctx, hr);
}

HRESULT native_copy_location(Context *ctx, const D3D12DDIARG_BUFFER_PLACEMENT *placement,
        D3D12DDIARG_PLACED_RESOURCE layout, vkdu_texture_copy_location &out) {
    if (!placement) return E_INVALIDARG;
    auto *resource = find_resource(ctx, placement->BaseAddress.UMD.hResource.pDrvPrivate);
    if (!resource) return E_INVALIDARG;
    out.offset = placement->BaseAddress.UMD.Offset;
    if (layout.Layout == D3D12DDI_RL_SELECT_SUBRESOURCE) {
        // The R0 WDK explicitly defines Offset as the subresource index here.
        if (layout.pLayout || resource->kind != VKDU_TEXTURE2D || out.offset > UINT_MAX) return E_INVALIDARG;
    } else if (layout.Layout == D3D12DDI_RL_PLACED_PHYSICAL_SUBRESOURCE_PITCHED) {
        if (!layout.pLayout || resource->kind != VKDU_BUFFER) return E_INVALIDARG;
        const auto &p = *static_cast<const D3D12DDIARG_PHYSICAL_SUBRESOURCE_PITCHED_LAYOUT *>(layout.pLayout);
        if ((!vkdu_texture_storage_format(p.Format) &&
             p.Format != DXGI_FORMAT_D32_FLOAT && p.Format != DXGI_FORMAT_D16_UNORM) ||
                p.PhysicalDepth != 1 || !p.PhysicalWidth || p.PhysicalWidth > 16384 ||
                !p.PhysicalHeight || p.PhysicalHeight > 16384)
            return E_INVALIDARG;
        // Windows reports the physical extent in texels. For BC formats, each
        // pitched row covers four texel rows, including padding at mip edges.
        const UINT rows = vkdu_bc_format_family(p.Format) ? (p.PhysicalHeight + 3) / 4 : p.PhysicalHeight;
        if (uint64_t(p.Pitch) * rows != p.SlicePitch) return E_INVALIDARG;
        out.footprint = 1; out.format = p.Format; out.width = p.PhysicalWidth;
        out.height = p.PhysicalHeight; out.depth = p.PhysicalDepth; out.row_pitch = p.Pitch;
    } else return E_NOTIMPL;
    if (!vkdu_object_retain(resource->backend)) return E_OUTOFMEMORY;
    out.resource = resource->backend;
    return S_OK;
}

void APIENTRY copy_texture(D3D12DDI_HCOMMANDLIST c, const D3D12DDIARG_BUFFER_PLACEMENT *dst,
        D3D12DDIARG_PLACED_RESOURCE dst_layout, UINT x, UINT y, UINT z,
        const D3D12DDIARG_BUFFER_PLACEMENT *src, D3D12DDIARG_PLACED_RESOURCE src_layout, const D3D12DDI_BOX *box) {
    auto *cmd = object(c.pDrvPrivate);
    if (!cmd || cmd->kind != VKDU_COMMAND_LIST) return;
    auto *ctx = cmd->context;
    const auto runtime = cmd->runtime_command;
    NativeHeapOperation op(ctx);
    if (!sampler_operation_live(op)) { error(ctx, DXGI_ERROR_DEVICE_REMOVED); return; }
    vkdu_texture_copy_location destination{}, source{};
    vkdu_box region{};
    if (box) {
        if (box->Left < 0 || box->Top < 0 || box->Front < 0 || box->Right < 0 || box->Bottom < 0 || box->Back < 0) {
            error(cmd, E_INVALIDARG); return;
        }
        region = {static_cast<UINT>(box->Left), static_cast<UINT>(box->Top), static_cast<UINT>(box->Front),
            static_cast<UINT>(box->Right), static_cast<UINT>(box->Bottom), static_cast<UINT>(box->Back)};
    }
    auto *command = cmd->backend;
    if (!vkdu_object_retain(command)) { error(ctx, E_OUTOFMEMORY); return; }
    AcquireSRWLockShared(&ctx->resources_lock);
    HRESULT hr = native_copy_location(ctx, dst, dst_layout, destination);
    if (SUCCEEDED(hr)) hr = native_copy_location(ctx, src, src_layout, source);
    ReleaseSRWLockShared(&ctx->resources_lock);
    {
        NativeBackendCall call(ctx);
        if (SUCCEEDED(hr)) hr = vkdu_command_texture_copy(command, &destination, x, y, z, &source, box ? &region : nullptr);
        vkdu_object_destroy(destination.resource); vkdu_object_destroy(source.resource); vkdu_object_destroy(command);
    }
    if (!sampler_operation_live(op)) hr = DXGI_ERROR_DEVICE_REMOVED;
    // Copy the error owner because the runtime command slot may have expired.
    Object error_owner{};
    error_owner.context = ctx; error_owner.kind = VKDU_COMMAND_LIST; error_owner.runtime_command = runtime;
    error(&error_owner, hr);
}
