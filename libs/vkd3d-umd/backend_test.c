/* SPDX-License-Identifier: LGPL-2.1-or-later */
#define COBJMACROS
#include "vkd3d.h"
#include "backend.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifndef _WIN32
#include <dlfcn.h>
#endif
#include "../../tests/shaders/command/headers/execute_indirect_cs.h"
#include "../../tests/shaders/descriptors/headers/update_root_descriptors.h"
#include "../../tests/shaders/resource/headers/cs_large_tbo_load.h"
#include "../../tests/shaders/descriptors/headers/overlapping_bindings.h"
#include "../../tests/shaders/sparse/headers/update_tile_mappings_smem.h"
#include "../../tests/shaders/command/headers/execute_indirect_multi_dispatch_root_constants.h"
#include "../../tests/shaders/resource/headers/cs_non_zeroed.h"

#define CHECK(expr) do { int32_t r = (expr); if (r < 0) { fprintf(stderr, "%s:%d: %s returned %08x\n", __FILE__, __LINE__, #expr, (unsigned)r); exit(1); } } while (0)
#define REJECT(expr) do { if ((expr) >= 0) { fprintf(stderr, "unexpected success: %s\n", #expr); exit(1); } } while (0)

static float test_linear_to_srgb(float value)
{
    return value <= 0.0031308f ? 12.92f * value : 1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
}

#include "backend_samplers_test.inc"
#include "backend_textures_test.inc"
#ifdef VKDU_ENABLE_TEST_DEVICE
#include "backend_subresources_test.inc"
#include "backend_resinfo_test.inc"
#endif
#include "backend_graphics_test.inc"
#include "backend_bundles_test.inc"
#include "backend_sm51_test.inc"
#ifdef VKDU_TEST_TOPOLOGY_OBSERVER
#include "backend_topology_clear_test.inc"
#endif
#include "backend_graphics_roots_test.inc"
#include "backend_format_test.inc"
#include "backend_depth_test.inc"
#include "backend_stencil_test.inc"
#ifdef VKDU_ENABLE_TEST_DEVICE
#include "backend_stencil_pixels_test.inc"
#include "backend_msaa_test.inc"
#include "backend_msaa_copy_test.inc"
#endif
#include "backend_msaa_bundle_test.inc"
#include "backend_msaa_observer_test.inc"
#include "backend_blend_test.inc"
#include "backend_typeless_test.inc"
#include "backend_root_clear_test.inc"
#include "backend_bundle_root_data_test.inc"
#include "backend_root_unbind_test.inc"
#include "backend_uav_clear_test.inc"
#include "backend_predication_test.inc"
#include "backend_predicated_attachments_test.inc"
#include "backend_attachment_subresources_test.inc"
#include "backend_mrt_test.inc"
#ifndef VKDU_TEST_MRT_BASELINE_ADAPTER
#include "backend_mrt_contracts_test.inc"
#endif
#include "backend_resource_copy_test.inc"
#include "backend_cached_heap_test.inc"
#include "backend_alias_test.inc"
#include "backend_vertex_test.inc"
#include "backend_heap_usage_test.inc"
#include "backend_native_compute_test.inc"
#include "backend_shader_stages_test.inc"
#include "backend_stream_output_limits_test.inc"
#include "backend_split_clip_test.inc"
#include "backend_distance_output_test.inc"
#include "backend_distance_link_test.inc"
#include "stage_stream_test_tokens.h"
#include "backend_multistream_test.inc"
#include "backend_multistream_raster_test.inc"
#include "backend_tessellation_test.inc"
#include "backend_tessellation_lines_test.inc"
#include "backend_queries_test.inc"

#ifdef VKDU_GPU_PROBE
static struct vkdu_adapter requested_adapter;

static int parse_hex32(const char *text, uint32_t *out)
{
    size_t length = strlen(text), i;
    uint32_t value = 0;
    if (!length || length > 8) return 0;
    for (i = 0; i < length; ++i) {
        unsigned digit;
        if (text[i] >= '0' && text[i] <= '9') digit = text[i] - '0';
        else if (text[i] >= 'a' && text[i] <= 'f') digit = text[i] - 'a' + 10;
        else if (text[i] >= 'A' && text[i] <= 'F') digit = text[i] - 'A' + 10;
        else return 0;
        value = (value << 4) | digit;
    }
    *out = value;
    return 1;
}

static int32_t validation_device_create(PFN_vkGetInstanceProcAddr loader, vkdu_device **out)
{
    return vkdu_device_create(loader, &requested_adapter, out);
}
#else
static int32_t validation_device_create(PFN_vkGetInstanceProcAddr loader, vkdu_device **out)
{
    return vkdu_test_device_create(loader, out);
}
#endif

static void check_retained_queue(vkdu_device *device)
{
    vkdu_object *queue = NULL, *allocator = NULL, *command = NULL, *fence = NULL;
    vkdu_object *upload = NULL, *readback = NULL;
    uint32_t *mapped, i;
    CHECK(vkdu_queue_create(device, 0, &queue));
    CHECK(vkdu_allocator_create(device, 0, &allocator));
    CHECK(vkdu_command_create(device, allocator, 0, &command));
    CHECK(vkdu_fence_create(device, 0, &fence));
    CHECK(vkdu_buffer_create(device, 4096, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(vkdu_buffer_create(device, 4096, 3, 0, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    if (vkdu_object_retain(NULL) || !vkdu_object_retain(queue) || !vkdu_object_retain(command)) {
        fprintf(stderr, "backend queue/list temporary ownership failed\n"); exit(1);
    }
    /* Destroy the original owners; only the temporary references remain. */
    vkdu_object_destroy(queue); vkdu_object_destroy(command);
    CHECK(vkdu_buffer_map(upload, 0, 0, (void **)&mapped));
    for (i = 0; i < 1024; ++i) mapped[i] = i ^ 0x13579bdf;
    CHECK(vkdu_buffer_unmap(upload, 0, 4096));
    CHECK(vkdu_command_copy(command, readback, 0, upload, 0, 4096));
    CHECK(vkdu_command_close(command));
    CHECK(vkdu_queue_execute(queue, 1, &command));
    CHECK(vkdu_queue_signal(queue, fence, 1));
    CHECK(vkdu_fence_wait(fence, 1, 30000));
    CHECK(vkdu_buffer_map(readback, 0, 4096, (void **)&mapped));
    for (i = 0; i < 1024; ++i) if (mapped[i] != (i ^ 0x13579bdf)) {
        fprintf(stderr, "retained queue readback[%u]=%u\n", i, mapped[i]); exit(1);
    }
    CHECK(vkdu_buffer_unmap(readback, 0, 0));
    vkdu_object_destroy(command); vkdu_object_destroy(queue);
    vkdu_object_destroy(allocator); vkdu_object_destroy(fence);
    vkdu_object_destroy(upload); vkdu_object_destroy(readback);
    puts("PASS retained backend queue/list ownership: 1024 words after original wrapper release");
}

static void check_constant_buffers(vkdu_device *device, vkdu_device *other)
{
    vkdu_object *constants = NULL, *foreign = NULL, *upload = NULL, *buffer = NULL, *readback = NULL;
    vkdu_object *cpu = NULL, *gpu = NULL, *queue = NULL, *allocator = NULL, *command = NULL, *fence = NULL;
    vkdu_object *cpu_second = NULL, *foreign_heap = NULL;
    vkdu_object *root = NULL, *table = NULL, *pipeline = NULL, *table_pipeline = NULL;
    struct vkdu_descriptor_range range = {D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0, 0, 1};
    struct vkdu_root_parameter params[2] = {{D3D12_ROOT_PARAMETER_TYPE_CBV, 0, 0, 0, 0},
        {D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 0, 0, 0}};
    uint32_t *mapped, round, i;
    CHECK(vkdu_buffer_create(device, 131072, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &constants));
    CHECK(vkdu_buffer_create(other, 256, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &foreign));
    CHECK(vkdu_buffer_create(device, 4096, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(vkdu_buffer_create(device, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, &buffer));
    CHECK(vkdu_buffer_create(device, 4096, 3, 0, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    CHECK(vkdu_buffer_map(constants, 0, 0, (void **)&mapped));
    memset(mapped, 0, 131072);
    mapped[64] = 37; mapped[65] = 0x13579bdf;
    mapped[128] = 941; mapped[129] = 0x2468ace0;
    CHECK(vkdu_buffer_unmap(constants, 0, 131072));
    CHECK(vkdu_buffer_map(upload, 0, 0, (void **)&mapped));
    for (i = 0; i < 1024; ++i) mapped[i] = 0xdeadbeef;
    CHECK(vkdu_buffer_unmap(upload, 0, 4096));
    CHECK(vkdu_heap_create(device, 0, 8, 0, &cpu));
    CHECK(vkdu_heap_create(device, 0, 8, 1, &gpu));
    CHECK(vkdu_heap_create(device, 0, 8, 0, &cpu_second));
    CHECK(vkdu_heap_create(other, 0, 8, 0, &foreign_heap));
    REJECT(vkdu_buffer_cbv(cpu, 8, constants, 0, 256));
    REJECT(vkdu_buffer_cbv(cpu, 1, constants, 1, 256));
    REJECT(vkdu_buffer_cbv(cpu, 1, constants, 0, 255));
    REJECT(vkdu_buffer_cbv(cpu, 1, constants, 0, 0));
    REJECT(vkdu_buffer_cbv(cpu, 1, constants, 0, 65792));
    REJECT(vkdu_buffer_cbv(cpu, 1, constants, 131072, 256));
    REJECT(vkdu_buffer_cbv(cpu, 1, constants, UINT64_MAX - 255, 256));
    REJECT(vkdu_buffer_cbv(cpu, 1, foreign, 0, 256));
    REJECT(vkdu_buffer_cbv(cpu, 1, NULL, 256, 256));
    CHECK(vkdu_buffer_cbv(cpu, 1, constants, 256, 65536));
    CHECK(vkdu_queue_create(device, 0, &queue));
    CHECK(vkdu_allocator_create(device, 0, &allocator));
    CHECK(vkdu_command_create(device, allocator, 0, &command));
    CHECK(vkdu_fence_create(device, 0, &fence));
    CHECK(vkdu_root_create(device, params, 2, 0, &root));
    CHECK(vkdu_pipeline_create(device, root, update_root_descriptors_code_dxbc, sizeof(update_root_descriptors_code_dxbc), &pipeline));
    params[0].type = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].ranges = &range; params[0].range_count = 1;
    CHECK(vkdu_root_create(device, params, 2, 0, &table));
    CHECK(vkdu_pipeline_create(device, table, update_root_descriptors_code_dxbc, sizeof(update_root_descriptors_code_dxbc), &table_pipeline));
    for (round = 0; round < 5; ++round) {
        uint32_t expected_index = round == 0 ? 37 : round == 2 ? 0 : 941;
        uint32_t expected_value = round == 0 ? 0x13579bdf : round == 2 ? 0 : 0x2468ace0;
        int use_table = round == 1 || round == 2 || round == 4;
        fprintf(stderr, "CBV round %u: %s\n", round, round == 4 ? "multiheap ranged copy and rejected late range" :
                use_table ? (round == 2 ? "null table" : "copied table") : "root buffer");
        if (round) {
            CHECK(vkdu_allocator_reset(allocator));
            CHECK(vkdu_command_reset(command, allocator));
            CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST));
        }
        /* Reset the entire output so previous writes cannot satisfy a later
         * readback, and check all untouched words as well as the shader write. */
        CHECK(vkdu_command_copy(command, buffer, 0, upload, 0, 4096));
        CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
        REJECT(vkdu_command_cbv(command, 0, constants, 256)); /* No root bound after reset. */
        CHECK(vkdu_command_root(command, use_table ? table : root));
        CHECK(vkdu_command_pipeline(command, use_table ? table_pipeline : pipeline));
        CHECK(vkdu_command_uav(command, 1, buffer, 0));
        REJECT(vkdu_command_cbv(command, 1, constants, 256));
        if (use_table) {
            if (round == 4) {
                struct vkdu_descriptor_span gather_dst[] = {{gpu, 3, 3}},
                    gather_src[] = {{cpu, 1, 1}, {cpu_second, 4, 2}},
                    scatter_dst[] = {{gpu, 6, 1}, {gpu, 0, 2}},
                    scatter_src[] = {{cpu_second, 4, 2}, {cpu, 1, 1}},
                    late_src[] = {{cpu, 1, 1}, {cpu_second, 7, 2}},
                    zero = {NULL, UINT32_MAX, 0}, repeat_dst = {gpu, 0, 2},
                    repeat_src[] = {{cpu, 1, 1}, {cpu, 1, 1}},
                    overlap_dst[] = {{cpu, 3, 1}, {cpu, 1, 1}},
                    overlap_src[] = {{cpu, 1, 1}, {cpu, 5, 1}};
                CHECK(vkdu_buffer_cbv(cpu, 1, constants, 256, 256));
                CHECK(vkdu_buffer_cbv(cpu_second, 4, constants, 512, 256));
                CHECK(vkdu_buffer_cbv(cpu_second, 5, constants, 256, 256));
                CHECK(vkdu_descriptor_copy_ranges(device, 0, 1, gather_dst, 2, gather_src));
                CHECK(vkdu_descriptor_copy_ranges(device, 0, 2, scatter_dst, 2, scatter_src));
                CHECK(vkdu_descriptor_copy_ranges(device, 0, 1, &repeat_dst, 2, repeat_src));
                CHECK(vkdu_descriptor_copy_ranges(device, 0, 1, &zero, 0, NULL));
                REJECT(vkdu_descriptor_copy_ranges(device, 0, 2, scatter_dst, 2, late_src));
                late_src[1] = (struct vkdu_descriptor_span){foreign_heap, 0, 2};
                REJECT(vkdu_descriptor_copy_ranges(device, 0, 2, scatter_dst, 2, late_src));
                late_src[1] = (struct vkdu_descriptor_span){gpu, 0, 2};
                REJECT(vkdu_descriptor_copy_ranges(device, 0, 2, scatter_dst, 2, late_src));
                REJECT(vkdu_descriptor_copy_ranges(device, 0, 2, overlap_dst, 2, overlap_src));
                REJECT(vkdu_descriptor_copy_ranges(device, 0, 1, scatter_dst, 2, scatter_src));
                REJECT(vkdu_descriptor_copy_ranges(device, 1, 2, scatter_dst, 2, scatter_src));
                REJECT(vkdu_descriptor_copy_ranges(device, 0, 2, NULL, 2, scatter_src));
                REJECT(vkdu_descriptor_copy_ranges(other, 0, 2, scatter_dst, 2, scatter_src));
                // The invalid late-source operations would overwrite slot6
                // with the wrong CBV if an early range escaped validation. The shader
                // below must still read index941/value2468ace0 from that slot.
            } else {
                CHECK(vkdu_buffer_cbv(cpu, 1, round == 1 ? constants : NULL, round == 1 ? 512 : 0, 256));
                CHECK(vkdu_descriptor_copy(gpu, 6, cpu, 1, 1));
            }
            CHECK(vkdu_command_heaps(command, 1, &gpu));
            CHECK(vkdu_command_table(command, 0, gpu, 5));
        } else {
            REJECT(vkdu_command_cbv(command, 0, constants, 1));
            REJECT(vkdu_command_cbv(command, 0, constants, 131072));
            REJECT(vkdu_command_cbv(command, 0, foreign, 0));
            CHECK(vkdu_command_cbv(command, 0, constants, round == 0 ? 256 : 512));
            /* Rejected zero-address bindings must not replace the valid CBV.
             * Reading a raw root address zero has no null-descriptor guarantee. */
            REJECT(vkdu_command_cbv(command, 0, NULL, 0));
            REJECT(vkdu_command_cbv(command, 0, NULL, 256));
        }
        CHECK(vkdu_command_dispatch(command, 1, 1, 1));
        CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
        CHECK(vkdu_command_copy(command, readback, 0, buffer, 0, 4096));
        CHECK(vkdu_command_close(command));
        CHECK(vkdu_queue_execute(queue, 1, &command));
        CHECK(vkdu_queue_signal(queue, fence, round + 1));
        CHECK(vkdu_fence_wait(fence, round + 1, 30000));
        CHECK(vkdu_buffer_map(readback, 0, 4096, (void **)&mapped));
        for (i = 0; i < 1024; ++i) {
            uint32_t expected = i == expected_index ? expected_value : 0xdeadbeef;
            if (mapped[i] != expected) {
                fprintf(stderr, "CBV round %u word %u: %08x expected %08x\n", round, i, mapped[i], expected);
                exit(1);
            }
        }
        CHECK(vkdu_buffer_unmap(readback, 0, 0));
    }
    CHECK(vkdu_device_status(device));
    vkdu_object_destroy(command); vkdu_object_destroy(allocator); vkdu_object_destroy(queue); vkdu_object_destroy(fence);
    vkdu_object_destroy(pipeline); vkdu_object_destroy(table_pipeline); vkdu_object_destroy(root); vkdu_object_destroy(table);
    vkdu_object_destroy(cpu); vkdu_object_destroy(gpu); vkdu_object_destroy(constants); vkdu_object_destroy(foreign);
    vkdu_object_destroy(cpu_second); vkdu_object_destroy(foreign_heap);
    vkdu_object_destroy(upload); vkdu_object_destroy(buffer); vkdu_object_destroy(readback);
    puts("PASS CBV root/table offsets, copied/null/ranged descriptors, atomic range validation, root address and alignment/device rejection: 5x1024 readbacks");
}

static void check_root_constants(vkdu_device *device)
{
    vkdu_object *upload = NULL, *buffer = NULL, *readback = NULL, *root = NULL, *bad = NULL;
    vkdu_object *queue = NULL, *allocator = NULL, *command = NULL, *fence = NULL, *pipeline = NULL;
    struct vkdu_root_parameter params[2] = {{D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 0, 0, 4},
        {D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 0, 0, 0}};
    uint32_t *mapped, values[4], expected[4], patch[2], round, i;
    params[0].constant_count = 0; REJECT(vkdu_root_create(device, params, 2, 0, &bad));
    params[0].constant_count = 65; REJECT(vkdu_root_create(device, params, 2, 0, &bad));
    params[0].constant_count = 63; REJECT(vkdu_root_create(device, params, 2, 0, &bad));
    params[0].constant_count = 4;
    CHECK(vkdu_root_create(device, params, 2, 0, &root));
    /* This HLSL cbuffer is one uint4, with no forbidden root-cbuffer array.
     * Four disjoint byte lanes make every retained/updated component visible. */
    CHECK(vkdu_pipeline_create(device, root, execute_indirect_multi_dispatch_root_constants_code_dxbc,
            sizeof(execute_indirect_multi_dispatch_root_constants_code_dxbc), &pipeline));
    CHECK(vkdu_buffer_create(device, 4096, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(vkdu_buffer_create(device, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, &buffer));
    CHECK(vkdu_buffer_create(device, 4096, 3, 0, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    CHECK(vkdu_buffer_map(upload, 0, 0, (void **)&mapped));
    for (i = 0; i < 1024; ++i) mapped[i] = 0xdeadbeef;
    CHECK(vkdu_buffer_unmap(upload, 0, 4096));
    CHECK(vkdu_queue_create(device, 0, &queue));
    CHECK(vkdu_allocator_create(device, 0, &allocator));
    CHECK(vkdu_command_create(device, allocator, 0, &command));
    CHECK(vkdu_fence_create(device, 0, &fence));
    for (round = 0; round < 2; ++round) {
        fprintf(stderr, "Root constants round %u: %s\n", round, round ? "partial offsets and same-root preservation after reset" : "bulk values and copied source lifetime");
        if (round) {
            CHECK(vkdu_allocator_reset(allocator));
            CHECK(vkdu_command_reset(command, allocator));
            CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST));
        }
        CHECK(vkdu_command_copy(command, buffer, 0, upload, 0, 4096));
        CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
        REJECT(vkdu_command_constants(command, 0, 0, 1, values));
        CHECK(vkdu_command_root(command, root));
        CHECK(vkdu_command_pipeline(command, pipeline));
        CHECK(vkdu_command_uav(command, 1, buffer, 0));
        for (i = 0; i < 4; ++i) values[i] = expected[i] = (i + round + 1) << (i * 8);
        CHECK(vkdu_command_constants(command, 0, 0, 4, values));
        /* The recorded constants must no longer reference this caller array. */
        memset(values, 0xff, sizeof(values));
        if (round) {
            CHECK(vkdu_command_root(command, root));
            for (i = 0; i < 2; ++i) patch[i] = expected[1 + i] = (i + 6) << ((i + 1) * 8);
            CHECK(vkdu_command_constants(command, 0, 1, 2, patch));
            values[0] = expected[3] = 0x80000000;
            CHECK(vkdu_command_constants(command, 0, 3, 1, values));
            memset(patch, 0xee, sizeof(patch)); values[0] = 0;
        }
        CHECK(vkdu_command_constants(command, 0, 4, 0, NULL));
        REJECT(vkdu_command_constants(command, 1, 0, 1, values));
        REJECT(vkdu_command_constants(command, UINT32_MAX, 0, 1, values));
        REJECT(vkdu_command_constants(command, 0, 3, 2, values));
        REJECT(vkdu_command_constants(command, 0, UINT32_MAX, 1, values));
        REJECT(vkdu_command_constants(command, 0, 0, 1, NULL));
        CHECK(vkdu_command_dispatch(command, 1, 1, 1));
        CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
        CHECK(vkdu_command_copy(command, readback, 0, buffer, 0, 4096));
        CHECK(vkdu_command_close(command));
        REJECT(vkdu_command_constants(command, 0, 0, 1, values));
        CHECK(vkdu_queue_execute(queue, 1, &command));
        CHECK(vkdu_queue_signal(queue, fence, round + 1));
        CHECK(vkdu_fence_wait(fence, round + 1, 30000));
        CHECK(vkdu_buffer_map(readback, 0, 4096, (void **)&mapped));
        for (i = 0; i < 1024; ++i) {
            uint32_t wanted = 0xdeadbeef;
            if (!i) wanted += expected[0] | expected[1] | expected[2] | expected[3];
            if (mapped[i] != wanted) {
                fprintf(stderr, "Root constants round %u word %u: %08x expected %08x\n", round, i, mapped[i], wanted);
                exit(1);
            }
        }
        CHECK(vkdu_buffer_unmap(readback, 0, 0));
    }
    CHECK(vkdu_device_status(device));
    vkdu_object_destroy(command); vkdu_object_destroy(allocator); vkdu_object_destroy(queue); vkdu_object_destroy(fence);
    vkdu_object_destroy(root); vkdu_object_destroy(pipeline); vkdu_object_destroy(upload);
    vkdu_object_destroy(buffer); vkdu_object_destroy(readback);
    puts("PASS root32 constants bulk/partial offsets, source lifetime, same-root preservation, reset and rejected updates: 2x1024 readbacks");
}

static void check_shader_resources(vkdu_device *device, vkdu_device *other)
{
    vkdu_object *input = NULL, *foreign = NULL, *denied = NULL, *constants = NULL;
    vkdu_object *upload = NULL, *buffer = NULL, *readback = NULL, *cpu = NULL, *gpu = NULL;
    vkdu_object *queue = NULL, *allocator = NULL, *command = NULL, *fence = NULL;
    vkdu_object *root = NULL, *pipeline = NULL;
    uint32_t *mapped, round, i, expected[1024];
    const uint32_t mapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    struct vkdu_descriptor_range range = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 1};
    struct vkdu_root_parameter params[5] = {{D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, 0, 0, 0, 0},
        {D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 0, 0, 0}, {D3D12_ROOT_PARAMETER_TYPE_CBV, 0, 0, 0, 0},
        {D3D12_ROOT_PARAMETER_TYPE_SRV, 0, 4, 0, 0}, {D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 2, 0, 0}};
    CHECK(vkdu_buffer_create(device, 262144, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &input));
    CHECK(vkdu_buffer_create(other, 256, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &foreign));
    CHECK(vkdu_buffer_create(device, 256, 1, D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON, &denied));
    CHECK(vkdu_buffer_create(device, 256, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &constants));
    CHECK(vkdu_buffer_create(device, 4096, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(vkdu_buffer_create(device, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, &buffer));
    CHECK(vkdu_buffer_create(device, 4096, 3, 0, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    CHECK(vkdu_buffer_map(input, 0, 0, (void **)&mapped));
    for (i = 0; i < 65536; ++i) mapped[i] = 0x13570000u ^ (i * 37u);
    CHECK(vkdu_buffer_unmap(input, 0, 262144));
    CHECK(vkdu_buffer_map(upload, 0, 0, (void **)&mapped));
    for (i = 0; i < 1024; ++i) mapped[i] = 0xdeadbeef;
    CHECK(vkdu_buffer_unmap(upload, 0, 4096));
    CHECK(vkdu_heap_create(device, 0, 8, 0, &cpu));
    CHECK(vkdu_heap_create(device, 0, 8, 1, &gpu));
    REJECT(vkdu_buffer_srv(cpu, 8, input, DXGI_FORMAT_R32_UINT, 0, 64, 0, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, foreign, DXGI_FORMAT_R32_UINT, 0, 64, 0, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, denied, DXGI_FORMAT_R32_UINT, 0, 64, 0, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 65536, 1, 0, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 65535, 2, 0, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, NULL, DXGI_FORMAT_R32_UINT, UINT64_MAX, 1, 0, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 0, 0, 0, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 0, 64, 0, 1, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_TYPELESS, 0, 64, 4, 1, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_UNKNOWN, 0, 64, 3, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_UNKNOWN, 0, 64, 2052, 0, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 0, 64, 0, 2, mapping));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 0, 64, 0, 0, 0));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 0, 64, 0, 0, mapping | 0x2000));
    REJECT(vkdu_buffer_srv(cpu, 1, input, DXGI_FORMAT_R32_UINT, 0, 64, 0, 0, mapping | 7));
    CHECK(vkdu_queue_create(device, 0, &queue));
    CHECK(vkdu_allocator_create(device, 0, &allocator));
    CHECK(vkdu_command_create(device, allocator, 0, &command));
    CHECK(vkdu_fence_create(device, 0, &fence));
    for (round = 0; round < 8; ++round) {
        int typed = round < 3, raw = round == 3 || round == 4;
        int root_binding = round == 4 || round == 6, null_binding = round == 1 || round == 7;
        uint32_t format = typed ? DXGI_FORMAT_R32_UINT : raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN;
        uint32_t count = typed ? 64 : raw ? 128 : 65528;
        const void *shader = typed ? (const void *)cs_large_tbo_load_code_dxbc : raw ?
            (const void *)overlapping_bindings_code_dxbc : (const void *)update_tile_mappings_smem_code_dxbc;
        size_t shader_bytes = typed ? sizeof(cs_large_tbo_load_code_dxbc) : raw ?
            sizeof(overlapping_bindings_code_dxbc) : sizeof(update_tile_mappings_smem_code_dxbc);
        fprintf(stderr, "SRV round %u: %s %s\n", round, typed ? "typed" : raw ? "raw" : "structured",
                root_binding ? "root offset" : null_binding ? "null table" : round == 2 ? "rejected swizzle preserves view" : "copied table offset");
        if (round) {
            CHECK(vkdu_allocator_reset(allocator));
            CHECK(vkdu_command_reset(command, allocator));
            vkdu_object_destroy(pipeline); vkdu_object_destroy(root); pipeline = root = NULL;
            CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST));
        }
        CHECK(vkdu_buffer_map(constants, 0, 0, (void **)&mapped));
        memset(mapped, 0, 256); mapped[0] = typed ? 23 : 64; mapped[1] = 32; mapped[2] = 3;
        CHECK(vkdu_buffer_unmap(constants, 0, 256));
        params[0].type = root_binding ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].ranges = root_binding ? NULL : &range; params[0].range_count = root_binding ? 0 : 1;
        params[1].shader_register = typed ? 1 : 0;
        CHECK(vkdu_root_create(device, params, raw ? 5 : 3, 0, &root));
        CHECK(vkdu_pipeline_create(device, root, shader, shader_bytes, &pipeline));
        CHECK(vkdu_command_copy(command, buffer, 0, upload, 0, 4096));
        CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
        REJECT(vkdu_command_srv(command, 0, input, 32));
        CHECK(vkdu_command_root(command, root));
        CHECK(vkdu_command_pipeline(command, pipeline));
        CHECK(vkdu_command_cbv(command, 2, constants, 0));
        CHECK(vkdu_command_uav(command, 1, buffer, 0));
        if (raw) {
            CHECK(vkdu_command_srv(command, 3, input, 256));
            CHECK(vkdu_command_uav(command, 4, buffer, 512));
        }
        REJECT(vkdu_command_srv(command, 1, input, 32));
        if (root_binding) {
            REJECT(vkdu_command_srv(command, 0, foreign, 0));
            REJECT(vkdu_command_srv(command, 0, denied, 0));
            REJECT(vkdu_command_srv(command, 0, input, 1));
            REJECT(vkdu_command_srv(command, 0, input, 262144));
            CHECK(vkdu_command_srv(command, 0, input, 32));
            REJECT(vkdu_command_srv(command, 0, NULL, 0));
        } else {
            CHECK(vkdu_buffer_srv(cpu, 1, null_binding ? NULL : input, format, 8, count,
                    typed || raw ? 0 : 4, raw ? 1 : 0, mapping));
            if (round == 2)
                REJECT(vkdu_buffer_srv(cpu, 1, input, format, 8, count, 0, 0,
                        (mapping & ~7u) | D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1));
            CHECK(vkdu_descriptor_copy(gpu, 6, cpu, 1, 1));
            CHECK(vkdu_command_heaps(command, 1, &gpu));
            CHECK(vkdu_command_table(command, 0, gpu, 5));
        }
        CHECK(vkdu_command_dispatch(command, typed || raw ? 1 : 4, 1, 1));
        CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
        CHECK(vkdu_command_copy(command, readback, 0, buffer, 0, 4096));
        CHECK(vkdu_command_close(command));
        CHECK(vkdu_queue_execute(queue, 1, &command));
        CHECK(vkdu_queue_signal(queue, fence, round + 1));
        CHECK(vkdu_fence_wait(fence, round + 1, 30000));
        for (i = 0; i < 1024; ++i) expected[i] = 0xdeadbeef;
        if (typed) {
            expected[6] = null_binding ? 0 : count;
            expected[7] = null_binding ? 0 : 0x13570000u ^ (31u * 37u);
        } else if (raw) {
            for (i = 0; i < 64; ++i) expected[i] = 0x13570000u ^ ((8u + i) * 37u);
            for (i = 0; i < 32; ++i) expected[128 + i] = 0x13570000u ^ ((64u + i) * 37u);
        } else {
            for (i = 0; i < 4; ++i) expected[i] = null_binding ? 0 : 0x13570000u ^ ((8u + i * 16384u) * 37u);
        }
        CHECK(vkdu_buffer_map(readback, 0, 4096, (void **)&mapped));
        for (i = 0; i < 1024; ++i) if (mapped[i] != expected[i]) {
            fprintf(stderr, "SRV round %u word %u: %08x expected %08x\n", round, i, mapped[i], expected[i]); exit(1);
        }
        CHECK(vkdu_buffer_unmap(readback, 0, 0));
    }
    CHECK(vkdu_device_status(device));
    vkdu_object_destroy(command); vkdu_object_destroy(allocator); vkdu_object_destroy(queue); vkdu_object_destroy(fence);
    vkdu_object_destroy(pipeline); vkdu_object_destroy(root); vkdu_object_destroy(cpu); vkdu_object_destroy(gpu);
    vkdu_object_destroy(input); vkdu_object_destroy(foreign); vkdu_object_destroy(denied); vkdu_object_destroy(constants);
    vkdu_object_destroy(upload); vkdu_object_destroy(buffer); vkdu_object_destroy(readback);
    puts("PASS typed/raw/structured SRVs, root/table offsets, copied/null descriptors, unsupported swizzle and ownership/range rejection: 8x1024 readbacks");
}

static void check_uav_barriers(vkdu_device *device, vkdu_device *other)
{
    vkdu_object *upload = NULL, *input = NULL, *feedback = NULL, *readback = NULL, *foreign = NULL;
    vkdu_object *queue = NULL, *allocator = NULL, *command = NULL, *fence = NULL, *root = NULL, *pipeline = NULL;
    vkdu_object *copy_allocator = NULL, *copy_command = NULL;
    struct vkdu_root_parameter parameters[2] = {{D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 0, 0, 0},
        {D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 1, 0, 0}};
    struct vkdu_resource_barrier ordered[2], invalid[2], many[17];
    uint32_t *mapped, round, pass, i;
    CHECK(vkdu_buffer_create(device, 8192, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(vkdu_buffer_create(device, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, &input));
    CHECK(vkdu_buffer_create(device, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, &feedback));
    CHECK(vkdu_buffer_create(device, 8192, 3, 0, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    CHECK(vkdu_buffer_create(other, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON, &foreign));
    CHECK(vkdu_queue_create(device, D3D12_COMMAND_LIST_TYPE_DIRECT, &queue));
    CHECK(vkdu_allocator_create(device, D3D12_COMMAND_LIST_TYPE_DIRECT, &allocator));
    CHECK(vkdu_command_create(device, allocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &command));
    CHECK(vkdu_allocator_create(device, D3D12_COMMAND_LIST_TYPE_COPY, &copy_allocator));
    CHECK(vkdu_command_create(device, copy_allocator, D3D12_COMMAND_LIST_TYPE_COPY, &copy_command));
    CHECK(vkdu_fence_create(device, 0, &fence));
    CHECK(vkdu_root_create(device, parameters, 2, 0, &root));
    CHECK(vkdu_pipeline_create(device, root, cs_non_zeroed_code_dxbc, sizeof(cs_non_zeroed_code_dxbc), &pipeline));
    ordered[0] = (struct vkdu_resource_barrier){VKDU_BARRIER_UAV, input, 0, 0};
    ordered[1] = (struct vkdu_resource_barrier){VKDU_BARRIER_UAV, feedback, 0, 0};
    CHECK(vkdu_command_barriers(command, 0, NULL));
    REJECT(vkdu_command_barriers(command, 1, NULL));
    REJECT(vkdu_command_barriers(command, 65537, ordered));
    REJECT(vkdu_command_barriers(copy_command, 2, ordered));
    invalid[0] = ordered[0]; invalid[1] = ordered[1]; invalid[1].resource = NULL;
    REJECT(vkdu_command_barriers(copy_command, 1, &invalid[1]));
    for (round = 0; round < 2; ++round) {
        const uint32_t sentinel = 0xcafe0000u + round;
        if (round) {
            CHECK(vkdu_allocator_reset(allocator));
            CHECK(vkdu_command_reset(command, allocator));
            CHECK(vkdu_command_transition(command, input, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST));
            CHECK(vkdu_command_transition(command, feedback, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST));
        }
        CHECK(vkdu_buffer_map(upload, 0, 0, (void **)&mapped));
        for (i = 0; i < 1024; ++i) mapped[i] = round && (i & 1) ? i + 1 : 0;
        for (i = 1024; i < 2048; ++i) mapped[i] = sentinel;
        mapped[1024] = 0;
        CHECK(vkdu_buffer_unmap(upload, 0, 8192));
        CHECK(vkdu_command_copy(command, input, 0, upload, 0, 4096));
        CHECK(vkdu_command_copy(command, feedback, 0, upload, 4096, 4096));
        CHECK(vkdu_command_transition(command, input, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
        CHECK(vkdu_command_transition(command, feedback, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
        CHECK(vkdu_command_root(command, root));
        CHECK(vkdu_command_pipeline(command, pipeline));
        CHECK(vkdu_command_uav(command, 0, input, 0));
        CHECK(vkdu_command_uav(command, 1, feedback, 0));
        for (pass = 0; pass < 4; ++pass) {
            CHECK(vkdu_command_dispatch(command, 1, 1, 1));
            if (pass == 3) break;
            if (round) {
                const struct vkdu_resource_barrier global = {VKDU_BARRIER_UAV, NULL, 0, 0};
                CHECK(vkdu_command_barriers(command, 1, &global));
            } else CHECK(vkdu_command_barriers(command, 2, ordered));
        }
        /* The first transition in each rejected batch must not reach the real
         * command list. The final valid transition below is still required. */
        invalid[0] = (struct vkdu_resource_barrier){VKDU_BARRIER_TRANSITION, input,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE};
        invalid[1] = (struct vkdu_resource_barrier){VKDU_BARRIER_UAV, foreign, 0, 0};
        REJECT(vkdu_command_barriers(command, 2, invalid));
        invalid[1].resource = upload; REJECT(vkdu_command_barriers(command, 2, invalid));
        invalid[1].resource = fence; REJECT(vkdu_command_barriers(command, 2, invalid));
        invalid[1].resource = feedback; invalid[1].before = 1;
        REJECT(vkdu_command_barriers(command, 2, invalid));
        invalid[1].before = 0; invalid[1].type = (enum vkdu_barrier_type)99;
        REJECT(vkdu_command_barriers(command, 2, invalid));
        for (i = 0; i < 17; ++i) many[i] = (struct vkdu_resource_barrier){VKDU_BARRIER_UAV, NULL, 0, 0};
        CHECK(vkdu_command_barriers(command, 17, many));
        CHECK(vkdu_command_transition(command, input, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
        CHECK(vkdu_command_transition(command, feedback, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
        CHECK(vkdu_command_copy(command, readback, 0, input, 0, 4096));
        CHECK(vkdu_command_copy(command, readback, 4096, feedback, 0, 4096));
        CHECK(vkdu_command_close(command));
        REJECT(vkdu_command_barriers(command, 2, ordered));
        CHECK(vkdu_queue_execute(queue, 1, &command));
        CHECK(vkdu_queue_signal(queue, fence, round + 1));
        CHECK(vkdu_fence_wait(fence, round + 1, 30000));
        CHECK(vkdu_buffer_map(readback, 0, 8192, (void **)&mapped));
        for (i = 0; i < 2048; ++i) {
            const uint32_t expected = i < 1024 ? 0xff : i == 1024 ? 3072 + round * 512 : sentinel;
            if (mapped[i] != expected) {
                fprintf(stderr, "UAV ordering round %u word %u: %08x expected %08x\n", round, i, mapped[i], expected); exit(1);
            }
        }
        CHECK(vkdu_buffer_unmap(readback, 0, 0));
        fprintf(stderr, "PASS UAV %s ordering: four dependent dispatches, 2048 words including sentinels\n",
            round ? "global" : "resource");
    }
    CHECK(vkdu_device_status(device));
    vkdu_object_destroy(command); vkdu_object_destroy(allocator); vkdu_object_destroy(queue); vkdu_object_destroy(fence);
    vkdu_object_destroy(copy_command); vkdu_object_destroy(copy_allocator);
    vkdu_object_destroy(root); vkdu_object_destroy(pipeline); vkdu_object_destroy(foreign);
    vkdu_object_destroy(input); vkdu_object_destroy(feedback); vkdu_object_destroy(upload); vkdu_object_destroy(readback);
    puts("PASS UAV resource/global ordering and atomic batch rejection: 2x2048 readbacks; CPU/GPU probe boundary unchanged");
}

static void check_indirect_dispatch(vkdu_device *device, vkdu_device *other)
{
    vkdu_object *upload = NULL, *arguments = NULL, *output = NULL, *readback = NULL, *foreign = NULL;
    vkdu_object *queue = NULL, *allocator = NULL, *command = NULL, *fence = NULL, *root = NULL, *pipeline = NULL;
    vkdu_object *signature = NULL, *foreign_signature = NULL, *rejected = NULL, *copy_allocator = NULL, *copy_command = NULL;
    struct vkdu_root_parameter parameter = {D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 0, 0, 0};
    const uint32_t gpu_counts[] = {0, 1, 2, 9, 0};
    const uint32_t expected_words[] = {0, 17, 41, 41, 73};
    uint32_t *mapped, i, round;
    CHECK(vkdu_buffer_create(device, 8192, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(vkdu_buffer_create(device, 4096, 1, 0, D3D12_RESOURCE_STATE_COPY_DEST, &arguments));
    CHECK(vkdu_buffer_create(device, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, &output));
    CHECK(vkdu_buffer_create(device, 4096, 3, 0, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    CHECK(vkdu_buffer_create(other, 4096, 1, 0, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, &foreign));
    CHECK(vkdu_dispatch_signature_create(device, 16, &signature));
    CHECK(vkdu_dispatch_signature_create(other, 16, &foreign_signature));
    REJECT(vkdu_dispatch_signature_create(device, 0, &rejected));
    REJECT(vkdu_dispatch_signature_create(device, 8, &rejected));
    REJECT(vkdu_dispatch_signature_create(device, 13, &rejected));
    CHECK(vkdu_queue_create(device, 0, &queue));
    CHECK(vkdu_allocator_create(device, 0, &allocator));
    CHECK(vkdu_command_create(device, allocator, 0, &command));
    CHECK(vkdu_allocator_create(device, 3, &copy_allocator));
    CHECK(vkdu_command_create(device, copy_allocator, 3, &copy_command));
    CHECK(vkdu_fence_create(device, 0, &fence));
    CHECK(vkdu_root_create(device, &parameter, 1, 0, &root));
    CHECK(vkdu_pipeline_create(device, root, execute_indirect_cs_code_dxbc, sizeof(execute_indirect_cs_code_dxbc), &pipeline));
    for (round = 0; round < 5; ++round) {
        const uint32_t sentinel = 0xabcd0000u + round;
        if (round) {
            CHECK(vkdu_allocator_reset(allocator)); CHECK(vkdu_command_reset(command, allocator));
            CHECK(vkdu_command_transition(command, arguments, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, D3D12_RESOURCE_STATE_COPY_DEST));
            CHECK(vkdu_command_transition(command, output, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST));
        }
        CHECK(vkdu_buffer_map(upload, 0, 0, (void **)&mapped));
        for (i = 0; i < 2048; ++i) mapped[i] = sentinel;
        // Three padded records at byte64; count at byte20 in the same GPU buffer.
        mapped[5] = gpu_counts[round];
        for (i = 0; i < 3; ++i) {
            mapped[16 + 4 * i] = i == 0 ? 17 : i == 1 ? 41 : 73;
            mapped[17 + 4 * i] = mapped[18 + 4 * i] = 1;
        }
        CHECK(vkdu_buffer_unmap(upload, 0, 8192));
        CHECK(vkdu_command_copy(command, arguments, 0, upload, 0, 4096));
        CHECK(vkdu_command_copy(command, output, 0, upload, 4096, 4096));
        CHECK(vkdu_command_transition(command, arguments, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT));
        CHECK(vkdu_command_transition(command, output, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
        CHECK(vkdu_command_root(command, root)); CHECK(vkdu_command_pipeline(command, pipeline));
        CHECK(vkdu_command_uav(command, 0, output, 0));
        REJECT(vkdu_command_execute_indirect(copy_command, signature, 2, arguments, 64, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, foreign_signature, 2, arguments, 64, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, foreign, 64, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, 64, foreign, 20));
        REJECT(vkdu_command_execute_indirect(command, fence, 2, arguments, 64, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, 65, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, UINT64_MAX - 3, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, signature, UINT32_MAX, arguments, 64, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, 4096 - 16, NULL, 0));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, 64, arguments, 21));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, 64, arguments, 4096));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, 64, NULL, 20));
        CHECK(vkdu_command_execute_indirect(command, signature, 0, arguments, 64, NULL, 0));
        CHECK(vkdu_command_execute_indirect(command, signature, round == 4 ? 3 : 2, arguments, 64,
                round == 4 ? NULL : arguments, round == 4 ? 0 : 20));
        CHECK(vkdu_command_transition(command, output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
        CHECK(vkdu_command_copy(command, readback, 0, output, 0, 4096));
        CHECK(vkdu_command_close(command));
        REJECT(vkdu_command_execute_indirect(command, signature, 2, arguments, 64, NULL, 0));
        CHECK(vkdu_queue_execute(queue, 1, &command)); CHECK(vkdu_queue_signal(queue, fence, round + 1));
        CHECK(vkdu_fence_wait(fence, round + 1, 30000));
        CHECK(vkdu_buffer_map(readback, 0, 4096, (void **)&mapped));
        for (i = 0; i < 1024; ++i) {
            const uint32_t expected = i < expected_words[round] ? i : sentinel;
            if (mapped[i] != expected) {
                fprintf(stderr, "FAIL indirect round%u word%u: %08x expected%08x\n", round, i, mapped[i], expected); exit(1);
            }
        }
        CHECK(vkdu_buffer_unmap(readback, 0, 0));
    }
    CHECK(vkdu_device_status(device));
    vkdu_object_destroy(signature); vkdu_object_destroy(foreign_signature);
    vkdu_object_destroy(command); vkdu_object_destroy(allocator); vkdu_object_destroy(queue); vkdu_object_destroy(fence);
    vkdu_object_destroy(copy_command); vkdu_object_destroy(copy_allocator); vkdu_object_destroy(root); vkdu_object_destroy(pipeline);
    vkdu_object_destroy(upload); vkdu_object_destroy(arguments); vkdu_object_destroy(output); vkdu_object_destroy(readback); vkdu_object_destroy(foreign);
    puts("PASS indirect dispatch GPU count0/1/2/clamp/absent, padded stride, nonzero offsets and rejected inputs: 5x1024 readbacks");
}

int main(int argc, char **argv)
{
#ifdef VKDU_ENABLE_TEST_DEVICE
    if (argc == 2 && !strcmp(argv[1], "--sm50-converter-control")) { check_sm50_converter_control(); return 0; }
    if (argc == 3 && !strcmp(argv[1], "--sm51-converter")) {
        char *end; unsigned long index = strtoul(argv[2], &end, 10);
        if (!*argv[2] || *end || index >= 6) return 2;
        check_sm51_converter(index); return 0;
    }
#endif
    PFN_vkGetInstanceProcAddr loader;
    vkdu_device *device = NULL, *wrong = NULL;
    vkdu_object *upload = NULL, *buffer = NULL, *readback = NULL;
    vkdu_object *queue = NULL, *allocator = NULL, *command = NULL, *root = NULL, *pipeline = NULL, *fence = NULL;
    vkdu_object *cpu_heap = NULL, *gpu_heap = NULL, *table_root = NULL, *table_pipeline = NULL, *foreign_heap = NULL;
    struct vkdu_adapter absent = {{0}, 0xffffffff, 0xffffffff};
    struct vkdu_root_parameter parameter = {4, 0, 0, 0, 0};
    uint32_t *mapped, i;
    uint64_t completed;
#ifdef _WIN32
    HMODULE module;
#else
    void *module;
#endif
#ifdef VKDU_GPU_PROBE
    uint32_t luid[2];
    /* The caller supplies the OS adapter LUID and the matching Vulkan IDs.
     * Production selection independently verifies all fields and Turnip's
     * driver ID. Never pick the first device or fall back to CPU Vulkan. */
    if (argc != 6 || strcmp(argv[1], "--adapter") ||
            !parse_hex32(argv[2], &luid[0]) || !parse_hex32(argv[3], &luid[1]) ||
            !parse_hex32(argv[4], &requested_adapter.vendor_id) ||
            !parse_hex32(argv[5], &requested_adapter.device_id)) {
        fprintf(stderr, "Usage: %s --adapter LUID_LOW_HEX LUID_HIGH_HEX VENDOR_HEX DEVICE_HEX\n", argv[0]);
        return 2;
    }
    memcpy(requested_adapter.luid, luid, sizeof(luid));
    printf("Production Turnip backend probe: LUID=%08x:%08x vendor=%08x device=%08x\n",
            luid[1], luid[0], requested_adapter.vendor_id, requested_adapter.device_id);
#else
    (void)argc;
    (void)argv;
#endif
#ifdef _WIN32
    module = LoadLibraryW(L"vulkan-1.dll");
    loader = module ? (PFN_vkGetInstanceProcAddr)GetProcAddress(module, "vkGetInstanceProcAddr") : NULL;
#else
    module = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    loader = module ? (PFN_vkGetInstanceProcAddr)dlsym(module, "vkGetInstanceProcAddr") : NULL;
#endif
    if (!loader) { fprintf(stderr, "Vulkan loader is required\n"); return 1; }
#ifdef VKDU_TEST_MSAA_DIAGNOSTICS
    msaa_real_gipa = loader; loader = msaa_observe_gipa;
#endif
    REJECT(vkdu_device_create(loader, &absent, &wrong));
    if (wrong) return 1;
    CHECK(validation_device_create(loader, &device));
#ifdef VKDU_ENABLE_TEST_DEVICE
    if (argc == 2 && (!strcmp(argv[1], "--msaa-bundle-requirements") || !strcmp(argv[1], "--msaa-bundle-state") || !strcmp(argv[1], "--msaa-bundle-pixels"))) {
        uint32_t mode = !strcmp(argv[1], "--msaa-bundle-requirements") ? 0 : !strcmp(argv[1], "--msaa-bundle-state") ? 1 : 2;
        check_msaa_bundles(device,mode); CHECK(vkdu_device_status(device)); vkdu_device_destroy(device); return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--bundle-root-data-only")) {
        check_bundle_root_data(device);vkdu_device_destroy(device);return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--bundles-only")) {
        CHECK(validation_device_create(loader, &wrong));check_bundles(device,wrong);
        vkdu_device_destroy(wrong);vkdu_device_destroy(device);return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--msaa-only") || !strcmp(argv[1], "--msaa-full-viewport-control") || !strcmp(argv[1], "--msaa-adjacent-only") || !strcmp(argv[1], "--msaa-nonrt-only") || !strcmp(argv[1], "--msaa-alias-copy-only") || !strcmp(argv[1], "--msaa-mask-controls") || !strcmp(argv[1], "--msaa-copy-samples"))) {
        CHECK(validation_device_create(loader, &wrong));
        if (!strcmp(argv[1], "--msaa-nonrt-only")) check_msaa_copy_nonrt(device);
        else if (!strcmp(argv[1], "--msaa-copy-samples")) check_msaa_copy_samples(device,wrong);
        else if (!strcmp(argv[1], "--msaa-mask-controls")) check_msaa_mask_controls(device,wrong);
        else if (!strcmp(argv[1], "--msaa-alias-copy-only")) check_msaa_alias_copy(device);
        else if (strcmp(argv[1], "--msaa-adjacent-only")) check_msaa_pixels(device, wrong, !strcmp(argv[1], "--msaa-only"));
        else {
            check_texture_copies(device, wrong); check_resource_copies(device, wrong);
            check_attachment_lifetime(device); check_predication_lifetime(device);
            check_attachment_subresources(device); check_mrt_contracts(device, wrong);
            puts("PASS MSAA adjacent single-sample copies, attachments and command lifetime");
        }
        CHECK(vkdu_device_status(device)); CHECK(vkdu_device_status(wrong));
        vkdu_device_destroy(wrong); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--stencil-only")) {
        CHECK(validation_device_create(loader, &wrong));
        check_stencil_pixels(device, wrong);
        CHECK(vkdu_device_status(device)); CHECK(vkdu_device_status(wrong));
        vkdu_device_destroy(wrong); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--stencil-baseline-d24s8") ||
            !strcmp(argv[1], "--stencil-baseline-d32s8"))) {
        int result = check_stencil_allocation(device, !strcmp(argv[1], "--stencil-baseline-d24s8") ?
            DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_D32_FLOAT_S8X24_UINT);
        CHECK(vkdu_device_status(device));
        vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return result;
    }
#ifdef VKDU_TEST_TOPOLOGY_OBSERVER
    if (argc == 2 && (!strcmp(argv[1], "--topology-clear-only") || !strcmp(argv[1], "--topology-engine-only") || !strcmp(argv[1], "--topology-indexed-only"))) {
        int result;
        CHECK(validation_device_create(loader, &wrong));
        result = check_topology_clear(device, !strcmp(argv[1], "--topology-engine-only"), !strcmp(argv[1], "--topology-indexed-only"));
        vkdu_device_destroy(wrong); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return result;
    }
#endif
    if (argc == 2 && !strcmp(argv[1], "--native-compute-only")) {
        check_native_compute_layout(device);
        CHECK(vkdu_device_status(device)); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--sm51-only") || !strcmp(argv[1], "--sm51-negative-space-swap"))) {
        uint32_t fixture;
        CHECK(validation_device_create(loader, &wrong));
        for (fixture=0;fixture<6;++fixture) check_sm51_converter(fixture);
        check_sm51_rejections();
        if (!strcmp(argv[1], "--sm51-only")) check_sm51_vs_pixels(device);
        check_sm51_ps_spaces(device, !strcmp(argv[1], "--sm51-negative-space-swap"));
        CHECK(vkdu_device_status(device)); CHECK(vkdu_device_status(wrong));
        vkdu_device_destroy(wrong);vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--upload-only")) {
        check_upload_footprints(device); vkdu_device_destroy(device); return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--mrt-only")) {
        CHECK(validation_device_create(loader, &wrong));
        check_mrt(device, wrong);
        check_mixed_targets(device);
#ifndef VKDU_TEST_MRT_BASELINE_ADAPTER
        check_mrt_contracts(device, wrong);
#endif
        vkdu_device_destroy(wrong); vkdu_device_destroy(device);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--root-unbind-only")) {
        CHECK(validation_device_create(loader, &wrong));
        check_root_unbind(device, wrong); check_root_argument_clear(device);
        CHECK(vkdu_device_status(device)); CHECK(vkdu_device_status(wrong));
        vkdu_device_destroy(wrong); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--heap-usage-original-only")) {
        vkdu_object *seed;
        CHECK(validation_device_create(loader, &wrong));
        /* Keep an actual READBACK chunk alive before creating CUSTOM heaps. */
        CHECK(vkdu_buffer_create(device, 4096, D3D12_HEAP_TYPE_READBACK, 0, D3D12_RESOURCE_STATE_COPY_DEST, &seed));
        check_cached_heaps(device, wrong); check_buffer_alias_copy(device);
        check_vertex_inputs(device, wrong, 0);
        check_vertex_inputs(device, wrong, 1); check_vertex_inputs(device, wrong, 2);
        vkdu_object_destroy(seed);
        CHECK(vkdu_device_status(device)); CHECK(vkdu_device_status(wrong));
        vkdu_device_destroy(wrong); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--heap-usage-adjacent-only")) {
        const char *text = getenv("VKDU_TEST_HEAP_USAGE_CASE");
        char *end;
        unsigned long test_case;
        if (!text || !*text) return 2;
        test_case = strtoul(text, &end, 10);
        if (*end || test_case > 3) return 2;
        check_heap_usage_pair(device, test_case);
        CHECK(vkdu_device_status(device)); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--attachment-subresources-only")) {
        check_attachment_subresources(device);
        CHECK(vkdu_device_status(device)); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--so-partial-only")) {
        CHECK(validation_device_create(loader, &wrong));
        check_geometry_output(device, wrong); check_stream_output_limits(device);
        check_split_clip_stream_output(device);
        check_stream_output_lifetime(device);
        CHECK(vkdu_device_status(device)); CHECK(vkdu_device_status(wrong));
        vkdu_device_destroy(wrong); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--resinfo-only") || !strcmp(argv[1], "--resinfo-valid-only") || !strcmp(argv[1], "--resinfo-null-only"))) {
        check_resinfo_dimensions(device, !strcmp(argv[1], "--resinfo-valid-only") ? 1 : !strcmp(argv[1], "--resinfo-null-only") ? 2 : 0);
        CHECK(vkdu_device_status(device)); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--subresources-only") || !strcmp(argv[1], "--subresources-uniform-only"))) {
        check_texture_subresources(device, !strcmp(argv[1], "--subresources-uniform-only"));
        CHECK(vkdu_device_status(device)); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--attachments-only")) {
        check_predicated_attachments(device); check_attachment_lifetime(device);
        CHECK(vkdu_device_status(device)); vkdu_device_destroy(device);
#ifdef _WIN32
        FreeLibrary(module);
#else
        dlclose(module);
#endif
        return 0;
    }
#endif
#ifdef VKDU_ENABLE_TEST_DEVICE
    if (argc==2 && !strcmp(argv[1],"--so-stream-only")) {
        puts("TEST ONLY: scoped multistream CPU Vulkan semantics");
        check_multistream_output(device);check_multistream_raster(device);
        vkdu_device_destroy(device);return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--distance-link-only")) {
        check_distance_link(device); vkdu_device_destroy(device); return 0;
    }
    if (argc==2 && !strcmp(argv[1],"--so-distance-only")) {
        puts("TEST ONLY: scoped distance output CPU Vulkan semantics");
        check_split_clip_stream_output(device); check_distance_output(device);
        vkdu_device_destroy(device);return 0;
    }
#endif
    {
        vkdu_object *native = (vkdu_object *)(uintptr_t)1;
        /* A normal device has no native provider or image opt-in. Never
         * interpret an arbitrary token as memory or fall back to a CPU copy. */
        if (vkdu_native_image_import(device, (void *)(uintptr_t)1, (void *)(uintptr_t)2,
                17, 7, 28, 128, 1, 0, &native) != (int32_t)0x887a0004 || native)
        { fprintf(stderr, "Native image import escaped explicit device opt-in\n"); return 1; }
    }
#ifdef VKDU_GPU_PROBE
    puts("Embedded backend GPU validation; Windows runtime DDI/Present acceptance remains separate");
#else
    puts("TEST ONLY: CPU Vulkan backend semantics, not VIOGPU or native Windows runtime proof");
#endif
    CHECK(vkdu_queue_create(device, 0, &queue));
    CHECK(vkdu_allocator_create(device, 0, &allocator));
    CHECK(vkdu_command_create(device, allocator, 0, &command));
    CHECK(vkdu_fence_create(device, 0, &fence));
    CHECK(vkdu_buffer_create(device, 4096, 2, 0, D3D12_RESOURCE_STATE_GENERIC_READ, &upload));
    CHECK(vkdu_buffer_create(device, 4096, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, &buffer));
    CHECK(vkdu_buffer_create(device, 4096, 3, 0, D3D12_RESOURCE_STATE_COPY_DEST, &readback));
    CHECK(vkdu_buffer_map(upload, 0, 0, (void **)&mapped));
    for (i = 0; i < 1024; ++i) mapped[i] = 0xdeadbeef;
    CHECK(vkdu_buffer_unmap(upload, 0, 4096));
    REJECT(vkdu_buffer_map(readback, 0, 4097, (void **)&mapped));
    REJECT(vkdu_command_copy(command, buffer, UINT64_MAX, upload, 0, 1));
    REJECT(vkdu_command_copy(command, buffer, 4095, upload, 0, 2));
    REJECT(vkdu_queue_execute(queue, 1, &command)); /* Must close before execution. */
    CHECK(vkdu_root_create(device, &parameter, 1, 0, &root));
    REJECT(vkdu_pipeline_create(device, root, "invalid", 7, &pipeline));
    if (pipeline) return 1;
    /* Use the same token form the native SM5 compute DDI receives. */
    CHECK(vkdu_pipeline_create_tokens(device, root, (const uint32_t *)execute_indirect_cs_code_dxbc + 21,
            execute_indirect_cs_code_dxbc[22], &pipeline));
    CHECK(vkdu_command_copy(command, buffer, 0, upload, 0, 4096));
    CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    CHECK(vkdu_command_root(command, root));
    CHECK(vkdu_command_pipeline(command, pipeline));
    CHECK(vkdu_command_uav(command, 0, buffer, 0));
    CHECK(vkdu_command_dispatch(command, 1024, 1, 1));
    CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
    CHECK(vkdu_command_copy(command, readback, 0, buffer, 0, 4096));
    CHECK(vkdu_command_close(command));
    REJECT(vkdu_command_dispatch(command, 1, 1, 1));
    CHECK(vkdu_queue_execute(queue, 1, &command));
    CHECK(vkdu_queue_signal(queue, fence, 1));
    CHECK(vkdu_fence_wait(fence, 1, 30000));
    CHECK(vkdu_fence_completed(fence, &completed));
    if (completed < 1) return 1;
    REJECT(vkdu_fence_wait(fence, 2, 0));
    CHECK(vkdu_buffer_map(readback, 0, 4096, (void **)&mapped));
    for (i = 0; i < 1024; ++i) if (mapped[i] != i) { fprintf(stderr, "readback[%u]=%u\n", i, mapped[i]); return 1; }
    CHECK(vkdu_buffer_unmap(readback, 0, 0));
    CHECK(vkdu_allocator_reset(allocator));
    CHECK(vkdu_command_reset(command, allocator));
    CHECK(vkdu_command_close(command));
    CHECK(vkdu_queue_execute(queue, 1, &command));
    CHECK(vkdu_queue_signal(queue, fence, 2));
    CHECK(vkdu_queue_wait(queue, fence, 2));
    CHECK(vkdu_fence_wait(fence, 2, 30000));
    /* Exercise an actual descriptor table with nonzero table and range offsets,
     * and a staging-to-shader-visible copy. Reinitialize data so the earlier
     * root-UAV dispatch cannot make this independent second readback pass. */
    CHECK(vkdu_heap_create(device, 0, 8, 0, &cpu_heap));
    CHECK(vkdu_heap_create(device, 0, 8, 1, &gpu_heap));
    CHECK(validation_device_create(loader, &wrong));
    CHECK(vkdu_heap_create(wrong, 0, 8, 0, &foreign_heap));
    {
        struct vkdu_descriptor_range range = {1, 1, 0, 0, 1};
        struct vkdu_root_parameter table = {0, 0, 0, 0, 0, &range, 1};
        uint32_t resolved = UINT32_MAX, stride = vkdu_descriptor_size(device, 0);
        if (!stride || !vkdu_heap_resolve(gpu_heap, vkdu_heap_start(gpu_heap, 1) + 4 * stride, 1, &resolved) || resolved != 4) return 1;
        if (vkdu_heap_resolve(gpu_heap, vkdu_heap_start(gpu_heap, 1) + 8 * stride, 1, &resolved) ||
            vkdu_heap_resolve(gpu_heap, vkdu_heap_start(gpu_heap, 1) + 1, 1, &resolved) || vkdu_heap_start(cpu_heap, 1)) return 1;
        REJECT(vkdu_descriptor_copy(gpu_heap, 4, foreign_heap, 2, 1));
        REJECT(vkdu_descriptor_copy(cpu_heap, 4, gpu_heap, 2, 1));
        REJECT(vkdu_descriptor_copy(gpu_heap, 8, cpu_heap, 2, 1));
        REJECT(vkdu_buffer_uav(cpu_heap, 2, buffer, DXGI_FORMAT_R32_TYPELESS, UINT64_MAX, 1, 0, 1, NULL, 0));
        REJECT(vkdu_buffer_uav(cpu_heap, 2, buffer, DXGI_FORMAT_R32_TYPELESS, 0, 1025, 0, 1, NULL, 0));
        CHECK(vkdu_buffer_uav(cpu_heap, 2, buffer, DXGI_FORMAT_R32_TYPELESS, 0, 1024, 0, 1, NULL, 0));
        CHECK(vkdu_descriptor_copy(gpu_heap, 4, cpu_heap, 2, 1));
        CHECK(vkdu_root_create(device, &table, 1, 0, &table_root));
        CHECK(vkdu_pipeline_create_tokens(device, table_root, (const uint32_t *)execute_indirect_cs_code_dxbc + 21,
                execute_indirect_cs_code_dxbc[22], &table_pipeline));
    }
    CHECK(vkdu_allocator_reset(allocator));
    CHECK(vkdu_command_reset(command, allocator));
    REJECT(vkdu_command_table(command, 0, gpu_heap, 3)); /* Reset erased binding state. */
    CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST));
    CHECK(vkdu_command_copy(command, buffer, 0, upload, 0, 4096));
    CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS));
    CHECK(vkdu_command_root(command, table_root));
    CHECK(vkdu_command_pipeline(command, table_pipeline));
    REJECT(vkdu_command_table(command, 0, gpu_heap, 3)); /* Heap must actually be bound. */
    REJECT(vkdu_command_heaps(command, 1, &cpu_heap));
    CHECK(vkdu_command_heaps(command, 1, &gpu_heap));
    REJECT(vkdu_command_table(command, 1, gpu_heap, 3));
    REJECT(vkdu_command_table(command, 0, gpu_heap, 7)); /* Range extends outside heap. */
    CHECK(vkdu_command_table(command, 0, gpu_heap, 3));
    CHECK(vkdu_command_dispatch(command, 1024, 1, 1));
    CHECK(vkdu_command_transition(command, buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE));
    CHECK(vkdu_command_copy(command, readback, 0, buffer, 0, 4096));
    CHECK(vkdu_command_close(command));
    CHECK(vkdu_queue_execute(queue, 1, &command));
    CHECK(vkdu_queue_signal(queue, fence, 3));
    CHECK(vkdu_fence_wait(fence, 3, 30000));
    CHECK(vkdu_buffer_map(readback, 0, 4096, (void **)&mapped));
    for (i = 0; i < 1024; ++i) if (mapped[i] != i) { fprintf(stderr, "descriptor readback[%u]=%u\n", i, mapped[i]); return 1; }
    CHECK(vkdu_buffer_unmap(readback, 0, 0));
    CHECK(vkdu_device_status(device));
    check_constant_buffers(device, wrong);
    check_root_constants(device);
#ifdef VKDU_ENABLE_TEST_DEVICE
    check_root_unbind(device, wrong);
    check_root_argument_clear(device);
#endif
    check_shader_resources(device, wrong);
    check_uav_clears(device, wrong);
    check_predication(device, wrong);
#ifdef VKDU_ENABLE_TEST_DEVICE
    check_predicated_attachments(device);
    check_attachment_subresources(device);
    check_mrt(device, wrong);
    check_mixed_targets(device);
#ifndef VKDU_TEST_MRT_BASELINE_ADAPTER
    check_mrt_contracts(device, wrong);
#endif
    check_texture_subresources(device, argc == 2 && !strcmp(argv[1], "--uniform-query-control"));
    check_resinfo_dimensions(device, 0);
    check_attachment_lifetime(device);
    check_predication_lifetime(device);
    check_predication_snapshot(device);
    check_predication_fallback(device, wrong);
#endif
#ifdef VKDU_ENABLE_TEST_DEVICE
    check_uav_clear_lifetime(device);
#endif
    check_uav_barriers(device, wrong);
    check_indirect_dispatch(device, wrong);
    check_retained_queue(device);
    check_samplers(device, wrong);
    check_upload_footprints(device);
    check_texture_copies(device, wrong);
#ifdef VKDU_ENABLE_TEST_DEVICE
    check_query_lifetime(device, wrong);
    check_vertex_lifetime(device);
    check_stream_output_lifetime(device);
#endif
    check_graphics(device, wrong);
    for (i=0;i<6;++i) check_sm51_converter(i);
    check_sm51_rejections();check_sm51_vs_pixels(device);check_sm51_ps_spaces(device,0);
    check_graphics_roots(device, wrong);
    check_native_formats(device);
    check_depth(device, wrong);
#ifdef VKDU_ENABLE_TEST_DEVICE
    check_stencil_pixels(device, wrong);
#endif
    check_blend(device);
    check_typeless_color(device);
    check_resource_copies(device, wrong);
    check_geometry_output(device, wrong);
    check_stream_output_limits(device);
    check_split_clip_stream_output(device);
    check_distance_output(device);
    check_distance_link(device);
    check_multistream_output(device);
    check_multistream_raster(device);
    check_tessellation(device);
    check_tessellation_lines(device);
    check_vertex_inputs(device, wrong, 0);
#ifdef VKDU_ENABLE_TEST_DEVICE
    check_cached_heaps(device, wrong);
    check_buffer_alias_copy(device);
    check_alias_lifetime(device);
    check_alias_switch(device, wrong);
    check_vertex_inputs(device, wrong, 1);
    check_vertex_inputs(device, wrong, 2);
#endif
    /* Caller follows D3D12 lifetime rules: reset/destroy only after completion. */
    vkdu_object_destroy(command); vkdu_object_destroy(allocator);
    vkdu_object_destroy(table_pipeline); vkdu_object_destroy(table_root);
    vkdu_object_destroy(gpu_heap); vkdu_object_destroy(cpu_heap);
    vkdu_object_destroy(foreign_heap); vkdu_device_destroy(wrong);
    vkdu_object_destroy(pipeline); vkdu_object_destroy(root);
    vkdu_object_destroy(readback); vkdu_object_destroy(buffer); vkdu_object_destroy(upload);
    vkdu_object_destroy(fence); vkdu_object_destroy(queue); vkdu_device_destroy(device);
#ifdef _WIN32
    FreeLibrary(module);
#else
    dlclose(module);
#endif
    puts("PASS root-UAV and descriptor-table compute, 2x1024 readbacks, nonzero offsets, descriptor copies, bounds/device/visibility rejection, reset, queue/fence and errors");
    return 0;
}
