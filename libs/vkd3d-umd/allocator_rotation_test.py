#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Run the allocator reset body with a deterministic clock and completion order."""
from pathlib import Path
import os
import subprocess
import tempfile

source = Path(__file__).with_name("backend.c").read_text()
begin = source.index("int32_t vkdu_allocator_reset(")
end = source.index("int32_t vkdu_command_create(", begin)
fixture = r"""
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <time.h>
typedef int32_t HRESULT;
typedef struct { unsigned ready; } ID3D12CommandAllocator;
typedef ID3D12CommandAllocator IUnknown;
typedef struct {
    IUnknown *object;
    ID3D12CommandAllocator *spare_allocators[4];
    uint32_t spare_count, allocator_generation, bundle_recordings, bundle_users;
} vkdu_object;
#define OBJ(t,a) ((a)->object)
#define VALID(a,t) ((a) != NULL)
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(*(a)))
#define E_INVALIDARG (-2)
#define FAILED(hr) ((hr) < 0)
#define SUCCEEDED(hr) ((hr) >= 0)
static unsigned ticks, creates, releases, resets, fail_create, fail_reset;
static ID3D12CommandAllocator pool[6], *last;
static uint64_t vkd3d_get_current_time_ns(void) { return ticks * 1000000ULL; }
#define sched_yield() (++ticks)
#define nanosleep(a,b) ((void)(a),++ticks)
#define ID3D12Device_CreateCommandAllocator(a,b,c,out) create(out)
#define ID3D12CommandAllocator_Release(a) (++releases)
static HRESULT create(void **out) {
    ++creates;
    *out = fail_create ? NULL : pool + 5;
    return fail_create ? -1 : 0;
}
static int vkd3d_wddm_allocator_pending(IUnknown *a) { return a->ready > ticks; }
static HRESULT ID3D12CommandAllocator_Reset(IUnknown *a) {
    ++resets; last = a; return fail_reset ? -1 : 0;
}
"""
cases = r"""
static vkdu_object setup(unsigned count) {
    vkdu_object a = {.object=pool, .spare_count=count};
    for (unsigned i=0; i<5; ++i) pool[i].ready = 300;
    for (unsigned i=0; i<count; ++i) a.spare_allocators[i] = pool+i+1;
    ticks=creates=releases=resets=fail_create=fail_reset=0; last=NULL;
    return a;
}
int main(void) {
    vkdu_object a;
    for (unsigned slot=0; slot<=4; ++slot) {
        for (unsigned done=0; done<=250; ++done) {
            a=setup(4);
            pool[slot].ready=done;
            assert(vkdu_allocator_reset(&a)==0);
            if (ticks!=done || last!=pool+slot) {
                fprintf(stderr,"slot=%u available=%u wakeups=%u reset=%td\n",slot,done,ticks,last-pool);
                return 1;
            }
            assert(resets==1 && a.allocator_generation==1 && a.object==last && !creates);
            for (unsigned j=0;j<4;++j) assert(a.spare_allocators[j]==pool+(j+1==slot ? 0 : j+1));
        }
    }
    a=setup(4);
    assert(vkdu_allocator_reset(&a)==0 && ticks==250 && last==pool);
    a=setup(0);
    assert(vkdu_allocator_reset(&a)==0 && creates==1 && !ticks && a.object==pool+5);
    assert(a.spare_count==1 && a.spare_allocators[0]==pool);
    a=setup(1); fail_create=1; pool[1].ready=20;
    assert(vkdu_allocator_reset(&a)==0 && creates==1 && ticks==20 && last==pool+1);
    for (unsigned count=0; count<=1; ++count) {
        a=setup(count); fail_reset=1; pool[1].ready=0;
        assert(vkdu_allocator_reset(&a)<0 && !a.allocator_generation && a.object==pool);
        assert(a.spare_count==count && releases==1-count);
        if (count) assert(a.spare_allocators[0]==pool+1);
    }
    a=setup(4); a.bundle_users=1;
    assert(vkdu_allocator_reset(&a)==E_INVALIDARG && !resets);
    puts("PASS 1255 completion orders, timeout, failed allocation, reset rollback and bundle guards");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'check'
    subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-Wall', '-Werror', '-x', 'c',
                    '-', '-o', str(exe)], input=fixture+source[begin:end]+cases, text=True, check=True)
    raise SystemExit(subprocess.run([exe]).returncode)
