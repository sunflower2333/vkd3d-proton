/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VKD3D_WDDM_PRIVATE_H
#define VKD3D_WDDM_PRIVATE_H
#include "vkd3d.h"
#include "mesa_wddm_runtime.h"
#include "mesa_wddm_pageable.h"
/* Outputs transfer at most three retained runtime tokens on success. */
HRESULT vkd3d_wddm_descriptor_backing(ID3D12DescriptorHeap *heap,
        uint32_t *count, struct mwd_allocation *allocations);
HRESULT vkd3d_wddm_query_backing(ID3D12QueryHeap *heap,
        uint32_t *count, struct mwd_allocation *allocations);
/* Separate private entrypoints leave the public create_info ABI unchanged. */
HRESULT vkd3d_create_device_wddm(const struct vkd3d_device_create_info *info,
        const struct mwd_device_create_info *runtime, REFIID iid, void **device);
HRESULT vkd3d_create_heap_wddm(ID3D12Device *device, const D3D12_HEAP_DESC *desc,
        void *owner, void *token, ID3D12Heap **heap);
HRESULT vkd3d_wddm_create_line_pipeline(ID3D12Device *device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc,
        D3D12_LINE_RASTERIZATION_MODE line_mode, ID3D12PipelineState **pipeline);
uint32_t vkd3d_wddm_buffer_uav_element_size(ID3D12Device *device, DXGI_FORMAT format);
HRESULT vkd3d_create_native_image_wddm(ID3D12Device *device, const D3D12_RESOURCE_DESC *desc,
        void *owner, void *token, uint32_t stride, int preserve_contents, ID3D12Resource **resource);
HRESULT vkd3d_wddm_queue_bind(ID3D12CommandQueue *queue, void *owner, void *token);
HRESULT vkd3d_wddm_queue_drain_enqueue(ID3D12CommandQueue *queue);
/* Submissions the fence worker has not yet retired for this allocator. */
uint32_t vkd3d_wddm_allocator_pending(ID3D12CommandAllocator *allocator);
/* Retained by the actual submission allocator through GPU completion/reset. */
HRESULT vkd3d_wddm_command_retain_query(ID3D12GraphicsCommandList *command,
        ID3D12QueryHeap *heap, ID3D12Resource *destination);
HRESULT vkd3d_wddm_command_retain_resources(ID3D12GraphicsCommandList *command,
        UINT count, ID3D12Resource *const *resources);
HRESULT vkd3d_wddm_command_prepare_present(ID3D12GraphicsCommandList *command,
        ID3D12Resource *source, ID3D12Resource *destination);
/* Clear both root-argument domains without resetting unrelated list state. */
HRESULT vkd3d_wddm_command_clear_root_arguments(ID3D12GraphicsCommandList *command);
/* Unlike the void API, propagate predicate scratch/command allocation errors. */
HRESULT vkd3d_wddm_command_set_predication(ID3D12GraphicsCommandList *command,
        ID3D12Resource *buffer, UINT64 offset, D3D12_PREDICATION_OP operation);
HRESULT vkd3d_wddm_command_prepare_attachment_clear(ID3D12GraphicsCommandList *command,
        D3D12_CPU_DESCRIPTOR_HANDLE handle, BOOL depth);
/* Private embedded-fence event ownership, not an OS monitored-fence import. */
struct vkd3d_wddm_fence_event;
HRESULT vkd3d_wddm_device_lost(ID3D12Device *device, HRESULT reason);
HRESULT vkd3d_wddm_fence_event_create(ID3D12Fence *fence, UINT64 value,
        struct vkd3d_wddm_fence_event **out);
HRESULT vkd3d_wddm_fence_event_wait(struct vkd3d_wddm_fence_event *event, UINT timeout_ms);
void vkd3d_wddm_fence_event_cancel(struct vkd3d_wddm_fence_event *event);
void vkd3d_wddm_fence_event_destroy(struct vkd3d_wddm_fence_event *event);
/* Internal UMD bundle bridge: caller validates primary type and owner identity. */
HRESULT vkd3d_wddm_command_retain_objects(ID3D12GraphicsCommandList *command, UINT count, IUnknown *const *objects);
HRESULT vkd3d_wddm_bundle_clear_root_arguments(ID3D12GraphicsCommandList *command);

#endif
