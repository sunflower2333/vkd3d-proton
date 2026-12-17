/* SPDX-License-Identifier: LGPL-2.1-or-later */
static Context *graphics_context;
static Object *graphics_slots[8];
static D3D12DDI_VIEWPORT *graphics_view_input;
static D3D12DDI_RECT *graphics_rect_input;
static float *graphics_color_input;
static bool graphics_locks_free;
static HANDLE graphics_runtime_seen;
static void APIENTRY graphics_command_error(D3D12DDI_HRTCOMMANDLIST runtime, HRESULT result) {
    graphics_runtime_seen = runtime.handle; reported = result;
}
static void graphics_poison() {
    auto *ctx = graphics_context;
    graphics_locks_free = TryAcquireSRWLockExclusive(&ctx->resources_lock) != 0;
    if (graphics_locks_free) ReleaseSRWLockExclusive(&ctx->resources_lock);
    const auto depth = ctx->error_mutex.suspend(); ctx->error_mutex.resume(depth);
    graphics_locks_free = graphics_locks_free && !depth && ctx->native_backend_calls == 1;
    for (auto *slot : graphics_slots) if (slot) {
        VioGpuD3D12BridgeUnbindObject(slot); std::memset(slot, 0xcc, sizeof(*slot));
    }
    if (graphics_view_input) std::memset(graphics_view_input, 0xcc, sizeof(*graphics_view_input));
    if (graphics_rect_input) std::memset(graphics_rect_input, 0xcc, sizeof(*graphics_rect_input));
    if (graphics_color_input) std::memset(graphics_color_input, 0xcc, sizeof(float) * 4);
}
#include "ddi_mrt_test.inc"
static int check_native_graphics() {
    Context ctx, foreign; ctx.backend = reinterpret_cast<vkdu_device *>(&next_base); ctx.report = capture;
    foreign.backend = reinterpret_cast<vkdu_device *>(&calls); foreign.report = capture;
    graphics_context = &ctx; graphics_calls = graphics_pipelines = 0; next_result = reported = S_OK;
    D3D12DDI_HDEVICE h{&ctx};
    D3D12DDI_DEVICE_FUNCS_CORE_0003 device{}; D3D12DDI_COMMAND_LIST_FUNCS_3D_0003 commands{};
    D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001 queue{};
    REQUIRE(VioGpuD3D12BridgeGetTables(&device, &commands, &queue) == S_OK);
    REQUIRE(commands.pfnClearRootArguments != nullptr);
    REQUIRE(commands.pfnClearUnorderedAccessViewUint && commands.pfnClearUnorderedAccessViewFloat);
    REQUIRE(commands.pfnSetPredication);
    REQUIRE(device.pfnCreateGeometryShader != nullptr);
    REQUIRE(device.pfnCalcPrivateGeometryShaderWithStreamOutput != nullptr);
    REQUIRE(device.pfnCreateGeometryShaderWithStreamOutput != nullptr);
    REQUIRE(commands.pfnSOSetTargets != nullptr);
    Object root{}, vs{}, ps{}, wrong{}, blend{}, raster{}, depth{}, pipeline{}, command{}, texture{}, heap{}, buffer{}, layout{};
    REQUIRE(bind(&ctx, &root, make_peer(ctx.backend, VKDU_ROOT), VKDU_ROOT) == S_OK);
    // Token validation and signature copying use the production DXBC builder.
    UINT vertex[] = {0x10050, 11, 0x04000060, 0x00101012, 0, 6, 0x04000067, 0x001020f2, 0, 1, 0x0100003e};
    UINT pixel[] = {0x50, 6, 0x03000065, 0x001020f2, 0, 0x0100003e};
    D3D12DDIARG_SIGNATURE_ENTRY input{}; input.SystemValue = static_cast<D3D10_SB_NAME>(6);
    input.Mask = 1; input.RegisterComponentType = static_cast<D3D10_SB_REGISTER_COMPONENT_TYPE>(1);
    D3D12DDIARG_SIGNATURE_ENTRY output{}; output.SystemValue = static_cast<D3D10_SB_NAME>(1);
    output.Mask = 15; output.RegisterComponentType = static_cast<D3D10_SB_REGISTER_COMPONENT_TYPE>(3);
    D3D12DDIARG_STAGE_IO_SIGNATURES io{}; io.NumInputSignatureEntries = io.NumOutputSignatureEntries = 1;
    io.pInputSignatureDeprecated = &input; io.pOutputSignatureDeprecated = &output;
    device.pfnCreateVertexShader(h, vertex, {&root}, {&vs}, &io, static_cast<D3D12DDI_CREATE_SHADER_FLAGS>(0));
    REQUIRE(vs.magic == object_magic && vs.native_graphics_tag == 1 && vs.shader[0] == 0x43425844);
    auto *vscode = vs.shader; const auto vscount = vs.shader_words;
    std::memset(vertex, 0xcc, sizeof(vertex)); input.Register = 17; output.Mask = 3;
    REQUIRE(vscode[10] < vscount * 4 && vscode[vscode[10] / 4 + 2] == 0x10050);
    device.pfnCreateVertexShader(h, pixel, {&root}, {&wrong}, &io, static_cast<D3D12DDI_CREATE_SHADER_FLAGS>(0));
    REQUIRE(!wrong.magic && reported == E_INVALIDARG);
    io.NumInputSignatureEntries = 0; output.SystemValue = static_cast<D3D10_SB_NAME>(0); output.Mask = 15;
    device.pfnCreatePixelShader(h, pixel, {&root}, {&ps}, &io, static_cast<D3D12DDI_CREATE_SHADER_FLAGS>(0));
    REQUIRE(ps.magic == object_magic && ps.native_graphics_tag == 2);
    D3D12DDI_BLEND_DESC bs{}; bs.RenderTarget[0].RenderTargetWriteMask = 15;
    D3D12DDI_RASTERIZER_DESC rs{}; rs.FillMode = static_cast<D3D12DDI_FILL_MODE>(3);
    rs.CullMode = static_cast<D3D12DDI_CULL_MODE>(1); rs.ScissorEnable = rs.DepthClipEnable = TRUE;
    D3D12DDI_DEPTH_STENCIL_DESC ds{};
    device.pfnCreateBlendState(h, &bs, {&blend}); device.pfnCreateRasterizerState(h, &rs, {&raster});
    device.pfnCreateDepthStencilState(h, &ds, {&depth});
    REQUIRE(blend.magic && raster.magic && depth.magic);
    D3D12DDIARG_INPUT_ELEMENT_DESC element{5, 12, DXGI_FORMAT_R32G32B32A32_FLOAT,
        D3D12DDI_INPUT_CLASSIFICIATION_PER_INSTANCE_DATA, 2, 7};
    D3D12DDIARG_CREATEELEMENTLAYOUT ld{&element, 1};
    REQUIRE(device.pfnCalcPrivateElementLayoutSize(h, &ld) == sizeof(Object));
    device.pfnCreateElementLayout(h, &ld, {&layout});
    REQUIRE(layout.magic && layout.native_graphics_tag == 6);
    element.InputRegister = 31; element.AlignedByteOffset = 2047;
    device.pfnCreateElementLayout(h, &ld, {&wrong});
    REQUIRE(!wrong.magic && reported == E_INVALIDARG);
    ld.NumElements = 33; device.pfnCreateElementLayout(h, &ld, {&wrong});
    REQUIRE(!wrong.magic && reported == E_INVALIDARG);
    D3D12DDIARG_CREATE_PIPELINE_STATE_0001 pso{};
    pso.hRootSignature = {&root}; pso.hVertexShader = {&vs}; pso.hPixelShader = {&ps};
    pso.hBlendState = {&blend}; pso.hRasterizerState = {&raster}; pso.hDepthStencilState = {&depth};
    pso.PrimitiveTopologyType = D3D12DDI_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets = pso.SampleDesc.Count = 1; pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pso.SampleMask = UINT32_MAX; pso.hDrvPipelineState = {&pipeline}; pso.NodeMask = 1;
    pso.hElementLayout = {&layout};
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_pipelines == 1 && graphics_state.write_mask == 15);
    REQUIRE(graphics_state.input_count == 1 && graphics_elements[0].reg == 7 && graphics_elements[0].offset == 12 &&
        graphics_elements[0].slot == 5 && graphics_elements[0].step_rate == 2 && graphics_elements[0].per_instance == 1);
    device.pfnDestroyPipelineState(h, {&pipeline});
    device.pfnDestroyRasterizerState(h, {&raster});
    rs.MultisampleEnable = TRUE;
    device.pfnCreateRasterizerState(h, &rs, {&raster});
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_state.topology_type == 3);
    device.pfnDestroyPipelineState(h, {&pipeline});
    pso.PrimitiveTopologyType = D3D12DDI_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK &&
        graphics_state.line_mode == D3D12DDI_LINE_RASTERIZATION_MODE_QUADRILATERAL_WIDE);
    device.pfnDestroyPipelineState(h, {&pipeline});
    device.pfnDestroyRasterizerState(h, {&raster});
    D3D12DDI_RASTERIZER_DESC_0102 modern{};
    modern.FillMode = rs.FillMode;
    modern.CullMode = rs.CullMode;
    modern.DepthClipEnable = rs.DepthClipEnable;
    modern.ScissorEnable = rs.ScissorEnable;
    for (const auto mode : {D3D12DDI_LINE_RASTERIZATION_MODE_QUADRILATERAL_NARROW,
            D3D12DDI_LINE_RASTERIZATION_MODE_ALPHA_ANTIALIASED}) {
        modern.LineRasterizationMode = mode;
        d0108_rasterizer(h, &modern, {&raster});
        REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_state.line_mode == mode);
        device.pfnDestroyPipelineState(h, {&pipeline});
        device.pfnDestroyRasterizerState(h, {&raster});
    }
    pso.PrimitiveTopologyType = D3D12DDI_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    rs.FillMode = D3D12DDI_FILL_MODE_WIREFRAME;
    device.pfnCreateRasterizerState(h, &rs, {&raster});
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == DXGI_ERROR_UNSUPPORTED);
    device.pfnDestroyRasterizerState(h, {&raster});
    rs.FillMode = D3D12DDI_FILL_MODE_SOLID;
    rs.MultisampleEnable = FALSE;
    device.pfnCreateRasterizerState(h, &rs, {&raster});
    REQUIRE(!check_native_mrt_pipeline(&ctx,h,device,pso,bs,blend));
    for (const auto format : {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM,
            DXGI_FORMAT_B8G8R8A8_UNORM_SRGB}) {
        pso.RTVFormats[0] = format;
        REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_state.format == format);
        device.pfnDestroyPipelineState(h, {&pipeline});
    }
    pso.RTVFormats[0] = DXGI_FORMAT_B8G8R8X8_UNORM;
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == DXGI_ERROR_UNSUPPORTED);
    pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    device.pfnDestroyDepthStencilState(h, {&depth});
    ds.DepthEnable = TRUE; ds.DepthWriteMask = D3D12DDI_DEPTH_WRITE_MASK_ALL; ds.DepthFunc = D3D12DDI_COMPARISON_FUNC_LESS;
    device.pfnCreateDepthStencilState(h, &ds, {&depth}); pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_state.depth_format == DXGI_FORMAT_D32_FLOAT &&
        graphics_state.depth_enable == 1 && graphics_state.depth_write == 1 && graphics_state.depth_func == 2);
    device.pfnDestroyPipelineState(h, {&pipeline}); pso.DSVFormat = DXGI_FORMAT_D16_UNORM;
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_state.depth_format == DXGI_FORMAT_D16_UNORM &&
        graphics_state.depth_enable == 1 && graphics_state.depth_write == 1 && graphics_state.depth_func == 2);
    device.pfnDestroyPipelineState(h, {&pipeline}); device.pfnDestroyDepthStencilState(h, {&depth});
    ds = {}; pso.DSVFormat = DXGI_FORMAT_UNKNOWN; device.pfnCreateDepthStencilState(h, &ds, {&depth});
    device.pfnDestroyBlendState(h, {&blend});
    bs.IndependentBlendEnable = TRUE; bs.RenderTarget[0].BlendEnable = TRUE;
    bs.RenderTarget[0].SrcBlend = bs.RenderTarget[0].SrcBlendAlpha = D3D12DDI_BLEND_BLEND_FACTOR;
    bs.RenderTarget[0].DestBlend = bs.RenderTarget[0].DestBlendAlpha = D3D12DDI_BLEND_INVBLEND_FACTOR;
    bs.RenderTarget[0].BlendOp = D3D12DDI_BLEND_OP_SUBTRACT; bs.RenderTarget[0].BlendOpAlpha = D3D12DDI_BLEND_OP_ADD;
    device.pfnCreateBlendState(h, &bs, {&blend});
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_state.blend_enable == 1 &&
        graphics_state.src_blend == 14 && graphics_state.dst_blend == 15 && graphics_state.blend_op == 2 &&
        graphics_state.src_blend_alpha == 14 && graphics_state.dst_blend_alpha == 15 && graphics_state.blend_op_alpha == 1);
    device.pfnDestroyPipelineState(h, {&pipeline}); device.pfnDestroyBlendState(h, {&blend});
    bs = {}; bs.RenderTarget[0].RenderTargetWriteMask = 15; device.pfnCreateBlendState(h, &bs, {&blend});
    pso.hElementLayout = {reinterpret_cast<void *>(1)};
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == E_INVALIDARG); pso.hElementLayout = {&layout};
    auto *layout_registry = ctx.graphics_objects; ctx.graphics_objects = layout.next;
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == E_INVALIDARG); ctx.graphics_objects = layout_registry;
    pso.hVertexShader = {&ps}; REQUIRE(device.pfnCreatePipelineState(h, &pso) == E_INVALIDARG); pso.hVertexShader = {&vs};
    pso.hPixelShader = {reinterpret_cast<void *>(1)};
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == E_INVALIDARG); pso.hPixelShader = {&ps};
    pso.NumRenderTargets = 2; REQUIRE(device.pfnCreatePipelineState(h, &pso) == DXGI_ERROR_UNSUPPORTED); pso.NumRenderTargets = 1;
    bs.RenderTarget[0].LogicOpEnable = TRUE;
    device.pfnCreateBlendState(h, &bs, {&wrong}); pso.hBlendState = {&wrong};
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == DXGI_ERROR_UNSUPPORTED);
    device.pfnDestroyBlendState(h, {&wrong}); pso.hBlendState = {&blend};
    REQUIRE(native_graphics_store(&foreign, &wrong, 3, &bs, sizeof(bs)) == S_OK);
    pso.hBlendState = {&wrong}; REQUIRE(device.pfnCreatePipelineState(h, &pso) == E_INVALIDARG);
    VioGpuD3D12BridgeUnbindObject(&wrong); pso.hBlendState = {&blend};
    // Creation may recurse into destruction of every shader/state/root slot.
    graphics_slots[0] = &root; graphics_slots[1] = &vs; graphics_slots[2] = &ps;
    graphics_slots[3] = &blend; graphics_slots[4] = &raster; graphics_slots[5] = &depth;
    graphics_slots[6] = &layout;
    graphics_hook = graphics_poison;
    REQUIRE(device.pfnCreatePipelineState(h, &pso) == S_OK && graphics_locks_free && !ctx.graphics_objects);
    REQUIRE(graphics_state.input_count == 1 && graphics_elements[0].reg == 7 && graphics_elements[0].offset == 12);
    graphics_hook = nullptr; for (auto &slot : graphics_slots) slot = nullptr;
    device.pfnDestroyPipelineState(h, {&pipeline});
    REQUIRE(bind(&ctx, &command, make_peer(ctx.backend, VKDU_COMMAND_LIST), VKDU_COMMAND_LIST) == S_OK);
    REQUIRE(bind(&ctx, &texture, make_peer(ctx.backend, VKDU_TEXTURE2D, 28), VKDU_TEXTURE2D) == S_OK);
    REQUIRE(bind(&ctx, &buffer, make_peer(ctx.backend, VKDU_BUFFER), VKDU_BUFFER) == S_OK);
    D3D12DDIARG_CREATE_DESCRIPTOR_HEAP_0001 hd{D3D12DDI_DESCRIPTOR_HEAP_TYPE_RTV, 8,
        D3D12DDI_DESCRIPTOR_HEAP_FLAG_CPU_VISIBLE, 1};
    REQUIRE(device.pfnCreateDescriptorHeap(h, &hd, {&heap}) == S_OK);
    D3D12DDI_CPU_DESCRIPTOR_HANDLE target{static_cast<SIZE_T>(test_start(heap.backend, 0) + 3 * 32)};
    D3D12DDIARG_CREATE_RENDER_TARGET_VIEW_0002 rtv{}; rtv.hDrvResource = {&texture};
    rtv.ResourceDimension = D3D12DDI_RD_TEXTURE2D; rtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rtv.Tex2D.ArraySize = 1;
    device.pfnCreateRenderTargetView(h, &rtv, target);
    REQUIRE(graphics_resource == texture.backend && graphics_index == 3);
    rtv.Tex2D.MipSlice = 1; rtv.Tex2D.FirstArraySlice = 1; rtv.Tex2D.ArraySize = 2;
    for (const auto format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
            DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB}) {
        peer(texture.backend)->type = format; rtv.Format = format;
        const auto prior = graphics_calls;
        device.pfnCreateRenderTargetView(h, &rtv, target);
        REQUIRE(graphics_calls == prior + 1 && graphics_resource == texture.backend && graphics_index == 3 &&
            attachment_view_mip == 1 && attachment_view_first_layer == 1 && attachment_view_layers == 2);
        rtv.Format = DXGI_FORMAT_R32_FLOAT;
        device.pfnCreateRenderTargetView(h, &rtv, target);
        REQUIRE(graphics_calls == prior + 1 && reported == E_INVALIDARG);
    }
    peer(texture.backend)->type = DXGI_FORMAT_R8G8B8A8_UNORM; rtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    unsigned before = graphics_calls;
    rtv.hDrvResource = {reinterpret_cast<void *>(1)}; device.pfnCreateRenderTargetView(h, &rtv, target);
    REQUIRE(graphics_calls == before && reported == E_INVALIDARG); rtv.hDrvResource = {&texture};
    auto *saved = ctx.resources; ctx.resources = nullptr; device.pfnCreateRenderTargetView(h, &rtv, target);
    REQUIRE(graphics_calls == before && reported == E_INVALIDARG); ctx.resources = saved;
    heap.descriptor_flags = 0; device.pfnCreateRenderTargetView(h, &rtv, target);
    REQUIRE(graphics_calls == before && reported == E_INVALIDARG); heap.descriptor_flags = hd.Flags;
    REQUIRE(!check_native_mrt_om(&ctx,&foreign,commands));
    commands.pfnOMSetRenderTargets({&command}, 1, &target, TRUE, nullptr);
    REQUIRE(graphics_resource == heap.backend && graphics_index == 3);
    commands.pfnDrawInstanced({&command}, 17, 3, 5, 7);
    REQUIRE(draw_count == 17 && draw_instances == 3 && draw_first == 5 && draw_instance == 7);
    commands.pfnDrawIndexedInstanced({&command}, 19, 2, 11, -13, 23);
    REQUIRE(draw_count == 19 && draw_instances == 2 && draw_first == 11 && draw_base == -13 && draw_instance == 23);
    D3D12DDI_INDEX_BUFFER_VIEW ib{buffer.address + 12, 24, DXGI_FORMAT_R16_UINT};
    commands.pfnIASetIndexBuffer({&command}, &ib);
    REQUIRE(graphics_resource == buffer.backend && graphics_offset == 12 && graphics_size == 24 && graphics_format == 57);
    ib.BufferLocation = 1; before = graphics_calls; commands.pfnIASetIndexBuffer({&command}, &ib);
    REQUIRE(graphics_calls == before && reported == E_INVALIDARG);
    D3D12DDI_VIEWPORT viewport{2, 3, 16, 12, 0, 1};
    graphics_view_input = &viewport; graphics_hook = graphics_poison;
    commands.pfnRsSetViewports({&command}, 1, &viewport);
    REQUIRE(graphics_locks_free && graphics_view.x == 2 && graphics_view.y == 3 && graphics_view.width == 16);
    graphics_view_input = nullptr; graphics_hook = nullptr;
    float factor[4] = {0.25f, 0.5f, 0.75f, 0.125f};
    graphics_color_input = factor; graphics_hook = graphics_poison;
    commands.pfnOmSetBlendFactor({&command}, factor);
    REQUIRE(graphics_locks_free && graphics_color[0] == 0.25f && graphics_color[2] == 0.75f && graphics_color[3] == 0.125f);
    graphics_color_input = nullptr; graphics_hook = nullptr;
    D3D12DDI_RECT rect{1, 2, 7, 8}; float color[4] = {0.25f, 0.5f, 0.75f, 1};
    graphics_rect_input = &rect; graphics_color_input = color; graphics_hook = graphics_poison;
    commands.pfnClearRenderTargetView({&command}, target, color, 1, &rect);
    REQUIRE(graphics_locks_free && graphics_rect.left == 1 && graphics_rect.bottom == 8 && graphics_color[2] == 0.75f);
    graphics_rect_input = nullptr; graphics_color_input = nullptr;
    // Callback error reporting must not touch a destroyed runtime command slot.
    command.runtime_command.handle = reinterpret_cast<HANDLE>(0x1357);
    ctx.runtime_device.handle = &ctx; ctx.runtime_callbacks.pfnSetCommandListErrorCb = graphics_command_error;
    graphics_slots[0] = &command; next_result = E_INVALIDARG; reported = S_OK;
    commands.pfnDrawIndexedInstanced({&command}, 3, 1, 0, -7, 0);
    REQUIRE(graphics_locks_free && reported == E_INVALIDARG && draw_base == -7 &&
            graphics_runtime_seen == reinterpret_cast<HANDLE>(0x1357));
    graphics_hook = nullptr; graphics_slots[0] = nullptr; next_result = S_OK;
    VioGpuD3D12BridgeUnbindObject(&texture); VioGpuD3D12BridgeUnbindObject(&heap); VioGpuD3D12BridgeUnbindObject(&buffer);
    REQUIRE(ctx.references == 1 && foreign.references == 1 && !ctx.resources && !ctx.descriptor_heaps);
    puts("PASS native graphics: production signature copy/stage checks, PSO restrictions, live RTV ownership, exact draw/index arguments and recursive slot/request destruction");
    return 0;
}
