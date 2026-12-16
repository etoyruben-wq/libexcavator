/*
 * gpu_vpack_stream_bench.cu (v1.1.1 Final Hardened)
 * Hardware PCIe H2D + VRAM Benchmark for NVIDIA (CUDA nvcc) and AMD (ROCm hipcc)
 *
 * Includes strict GPU-side bounds checking (node_idx < total_nodes && slot < pool_used)
 * and transparent breakdown of all allocated VRAM buffers (headers, pool, locks, patch stream).
 */

#include "libexcavator.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#if defined(__HIP_PLATFORM_AMD__) || defined(__USE_HIP__)
  #include <hip/hip_runtime.h>
  #define GPU_API_NAME            "AMD ROCm HIP"
  #define gpuMalloc               hipMalloc
  #define gpuFree                 hipFree
  #define gpuHostAlloc            hipHostMalloc
  #define gpuHostFree             hipHostFree
  #define gpuHostAllocDefault     hipHostMallocDefault
  #define gpuMemcpy               hipMemcpy
  #define gpuMemcpyAsync          hipMemcpyAsync
  #define gpuMemcpyHostToDevice   hipMemcpyHostToDevice
  #define gpuMemcpyDeviceToHost   hipMemcpyDeviceToHost
  #define gpuEvent_t              hipEvent_t
  #define gpuEventCreate          hipEventCreate
  #define gpuEventRecord          hipEventRecord
  #define gpuEventSynchronize     hipEventSynchronize
  #define gpuEventElapsedTime     hipEventElapsedTime
  #define gpuEventDestroy         hipEventDestroy
  #define gpuDeviceSynchronize    hipDeviceSynchronize
  #define gpuGetDeviceProperties  hipGetDeviceProperties
  #define gpuDeviceProp_t         hipDeviceProp_t
  #define gpuError_t              hipError_t
  #define gpuSuccess              hipSuccess
  #define gpuGetErrorString       hipGetErrorString
#else
  #include <cuda_runtime.h>
  #define GPU_API_NAME            "NVIDIA CUDA"
  #define gpuMalloc               cudaMalloc
  #define gpuFree                 cudaFree
  #define gpuHostAlloc            cudaHostAlloc
  #define gpuHostFree             cudaFreeHost
  #define gpuHostAllocDefault     cudaHostAllocDefault
  #define gpuMemcpy               cudaMemcpy
  #define gpuMemcpyAsync          cudaMemcpyAsync
  #define gpuMemcpyHostToDevice   cudaMemcpyHostToDevice
  #define gpuMemcpyDeviceToHost   cudaMemcpyDeviceToHost
  #define gpuEvent_t              cudaEvent_t
  #define gpuEventCreate          cudaEventCreate
  #define gpuEventRecord          cudaEventRecord
  #define gpuEventSynchronize     cudaEventSynchronize
  #define gpuEventElapsedTime     cudaEventElapsedTime
  #define gpuEventDestroy         cudaEventDestroy
  #define gpuDeviceSynchronize    cudaDeviceSynchronize
  #define gpuGetDeviceProperties  cudaGetDeviceProperties
  #define gpuDeviceProp_t         cudaDeviceProp
  #define gpuError_t              cudaError_t
  #define gpuSuccess              cudaSuccess
  #define gpuGetErrorString       cudaGetErrorString
#endif

#define GPU_CHECK(call) do { \
    gpuError_t err = (call); \
    if (err != gpuSuccess) { \
        fprintf(stderr, "GPU Error at %s:%d -> %s\n", __FILE__, __LINE__, gpuGetErrorString(err)); \
        exit(1); \
    } \
} while (0)

__global__ void k_vpack_patch_active_vram(const exc_block64_hdr_t * __restrict__ d_headers,
                                          const uint64_t          * __restrict__ d_locks,
                                          int16_t                 * __restrict__ d_pool,
                                          const exc_frame_patch_t * __restrict__ d_patches,
                                          uint32_t num_patches,
                                          uint32_t total_nodes,
                                          uint32_t pool_used) {
    uint32_t tid = blockIdx.x * blockDim.x + threadIdx.x;
    if (tid >= num_patches) return;

    exc_frame_patch_t pkt = d_patches[tid];
    if (pkt.node_idx >= total_nodes || pkt.new_val_q14 == 0) return;

    uint32_t blk = pkt.node_idx >> 6;
    uint32_t bit = pkt.node_idx & 63U;
    uint64_t m   = 1ULL << bit;

    if (d_locks && ((d_locks[blk] & m) != 0ULL)) return;

    exc_block64_hdr_t hdr = d_headers[blk];
    if ((hdr.active_mask64 & m) == 0ULL) return;

    uint32_t rank = (uint32_t)__popcll((unsigned long long)(hdr.active_mask64 & (m - 1ULL)));
    if (hdr.pool_offset <= pool_used && rank < (pool_used - hdr.pool_offset)) {
        d_pool[hdr.pool_offset + rank] = pkt.new_val_q14;
    }
}

__global__ void k_vpack_unpack_vram(const exc_block64_hdr_t * __restrict__ d_headers,
                                    const int16_t           * __restrict__ d_pool,
                                    int16_t                 * __restrict__ d_out_dense,
                                    uint32_t total_nodes,
                                    uint32_t pool_used) {
    uint32_t idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx >= total_nodes) return;

    uint32_t blk = idx >> 6;
    uint32_t bit = idx & 63U;
    uint64_t m   = 1ULL << bit;

    exc_block64_hdr_t hdr = d_headers[blk];
    if ((hdr.active_mask64 & m) == 0ULL) {
        d_out_dense[idx] = 0;
    } else {
        uint32_t rank = (uint32_t)__popcll((unsigned long long)(hdr.active_mask64 & (m - 1ULL)));
        if (hdr.pool_offset <= pool_used && rank < (pool_used - hdr.pool_offset)) {
            d_out_dense[idx] = d_pool[hdr.pool_offset + rank];
        } else {
            d_out_dense[idx] = 0;
        }
    }
}

static uint64_t g_gpu_rng = 0x565041434B323036ULL;
static inline uint64_t gpu_rng_u64(void) {
    uint64_t z = (g_gpu_rng += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

int main(void) {
    gpuDeviceProp_t prop;
    GPU_CHECK(gpuGetDeviceProperties(&prop, 0));

    const uint32_t total_nodes       = 33554432U;
    const uint32_t num_blocks        = total_nodes >> 6;
    const uint32_t num_frames        = 60U;
    const uint32_t patches_per_frame = 65536U;
    const size_t   raw_bytes         = (size_t)total_nodes * sizeof(int16_t);
    const size_t   lock_bytes        = (size_t)num_blocks * sizeof(uint64_t);
    const size_t   hdr_bytes         = (size_t)num_blocks * sizeof(exc_block64_hdr_t);
    const size_t   patch_buf_bytes   = (size_t)patches_per_frame * sizeof(exc_frame_patch_t);

    printf("==============================================================================\n");
    printf(" libexcavator v1.1.1 Hardware GPU Benchmark [%s] -> %s\n", GPU_API_NAME, prop.name);
    printf("==============================================================================\n");

    int16_t  *h_pinned_dense = NULL;
    int16_t  *h_gpu_verify   = (int16_t *)exc_aligned_alloc64(raw_bytes);
    uint64_t *h_locks        = (uint64_t *)exc_aligned_alloc64(lock_bytes);
    GPU_CHECK(gpuHostAlloc((void **)&h_pinned_dense, raw_bytes, gpuHostAllocDefault));

    memset(h_pinned_dense, 0, raw_bytes);
    memset(h_locks, 0, lock_bytes);

    uint32_t *dyn_idx = (uint32_t *)malloc((size_t)(total_nodes / 4U) * sizeof(uint32_t));
    uint32_t dyn_cnt = 0;

    for (uint32_t blk = 0; blk < num_blocks; ++blk) {
        if ((gpu_rng_u64() % 100ULL) < 30ULL) {
            uint32_t base = blk << 6;
            for (uint32_t bit = 0; bit < 64; ++bit) {
                uint64_t r = gpu_rng_u64();
                if ((r % 100ULL) < 67ULL) {
                    int16_t v = (int16_t)((int32_t)(r % 30000ULL) - 15000);
                    if (v == 0) v = EXC_Q14_ONE;
                    h_pinned_dense[base + bit] = v;
                    if (((r >> 16) % 4ULL) == 0ULL) h_locks[blk] |= (1ULL << bit);
                    else dyn_idx[dyn_cnt++] = base + bit;
                }
            }
        }
    }

    exc_vpack_arena_t arena;
    if (exc_arena_pack_raw(&arena, h_pinned_dense, h_locks, total_nodes) != EXC_OK ||
        exc_arena_validate(&arena) != EXC_OK) {
        fprintf(stderr, "Arena pack/validate failed!\n");
        return 1;
    }
    const size_t pool_bytes = (size_t)arena.pool_used * sizeof(int16_t);

    exc_frame_patch_t *h_pinned_patches = NULL;
    GPU_CHECK(gpuHostAlloc((void **)&h_pinned_patches, (size_t)num_frames * patch_buf_bytes, gpuHostAllocDefault));

    for (uint32_t f = 0; f < num_frames; ++f) {
        exc_frame_patch_t *fp = &h_pinned_patches[(size_t)f * patches_per_frame];
        uint32_t stride = dyn_cnt / patches_per_frame;
        if (stride == 0) stride = 1;
        uint32_t offset = (f * 997U) % stride;
        for (uint32_t p = 0; p < patches_per_frame; ++p) {
            uint64_t r = gpu_rng_u64();
            int16_t nv = (int16_t)((int32_t)(r % 32000ULL) - 16000);
            if (nv == 0) nv = 512;
            fp[p].node_idx    = dyn_idx[offset + p * stride];
            fp[p].new_val_q14 = nv;
            fp[p].tag         = 1U;
        }
    }

    int16_t           *d_dense   = NULL;
    exc_block64_hdr_t *d_headers = NULL;
    uint64_t          *d_locks   = NULL;
    int16_t           *d_pool    = NULL;
    exc_frame_patch_t *d_patches = NULL;

    GPU_CHECK(gpuMalloc((void **)&d_dense,   raw_bytes));
    GPU_CHECK(gpuMalloc((void **)&d_headers, hdr_bytes));
    GPU_CHECK(gpuMalloc((void **)&d_locks,   lock_bytes));
    GPU_CHECK(gpuMalloc((void **)&d_pool,    pool_bytes));
    GPU_CHECK(gpuMalloc((void **)&d_patches, patch_buf_bytes));

    GPU_CHECK(gpuMemcpy(d_headers, arena.headers,      hdr_bytes,  gpuMemcpyHostToDevice));
    GPU_CHECK(gpuMemcpy(d_locks,   arena.lock_masks,   lock_bytes, gpuMemcpyHostToDevice));
    GPU_CHECK(gpuMemcpy(d_pool,    arena.payload_pool, pool_bytes, gpuMemcpyHostToDevice));

    gpuEvent_t ev_start, ev_stop;
    GPU_CHECK(gpuEventCreate(&ev_start));
    GPU_CHECK(gpuEventCreate(&ev_stop));

    GPU_CHECK(gpuEventRecord(ev_start, 0));
    for (uint32_t f = 0; f < num_frames; ++f) {
        const exc_frame_patch_t *fp = &h_pinned_patches[(size_t)f * patches_per_frame];
        for (uint32_t p = 0; p < patches_per_frame; ++p) {
            uint32_t idx = fp[p].node_idx;
            if ((h_locks[idx >> 6] & (1ULL << (idx & 63U))) == 0ULL) {
                h_pinned_dense[idx] = fp[p].new_val_q14;
            }
        }
        GPU_CHECK(gpuMemcpyAsync(d_dense, h_pinned_dense, raw_bytes, gpuMemcpyHostToDevice, 0));
    }
    GPU_CHECK(gpuEventRecord(ev_stop, 0));
    GPU_CHECK(gpuEventSynchronize(ev_stop));
    float ms_dense = 0.0f;
    GPU_CHECK(gpuEventElapsedTime(&ms_dense, ev_start, ev_stop));

    uint32_t threads = 256U;
    uint32_t blocks  = (patches_per_frame + threads - 1U) / threads;

    GPU_CHECK(gpuEventRecord(ev_start, 0));
    for (uint32_t f = 0; f < num_frames; ++f) {
        const exc_frame_patch_t *fp = &h_pinned_patches[(size_t)f * patches_per_frame];
        GPU_CHECK(gpuMemcpyAsync(d_patches, fp, patch_buf_bytes, gpuMemcpyHostToDevice, 0));
        k_vpack_patch_active_vram<<<blocks, threads>>>(
            d_headers, d_locks, d_pool, d_patches, patches_per_frame, total_nodes, arena.pool_used
        );
    }
    GPU_CHECK(gpuEventRecord(ev_stop, 0));
    GPU_CHECK(gpuEventSynchronize(ev_stop));
    float ms_vpack = 0.0f;
    GPU_CHECK(gpuEventElapsedTime(&ms_vpack, ev_start, ev_stop));

    uint32_t u_blocks = (total_nodes + threads - 1U) / threads;
    k_vpack_unpack_vram<<<u_blocks, threads>>>(d_headers, d_pool, d_dense, total_nodes, arena.pool_used);
    GPU_CHECK(gpuDeviceSynchronize());
    GPU_CHECK(gpuMemcpy(h_gpu_verify, d_dense, raw_bytes, gpuMemcpyDeviceToHost));

    uint32_t crc_host = exc_crc32_bytes(h_pinned_dense, raw_bytes);
    uint32_t crc_vram = exc_crc32_bytes(h_gpu_verify, raw_bytes);

    int64_t ms_dense_x100 = (int64_t)(ms_dense * 100.0f);
    int64_t ms_vpack_x100 = (int64_t)(ms_vpack * 100.0f);
    int64_t speedup_x100  = (ms_vpack_x100 > 0) ? ((ms_dense_x100 * 100) / ms_vpack_x100) : 0;

    printf(" VRAM Buffer Breakdown    : Headers=%zu KiB + Pool=%zu KiB (Core=%zu KiB)\n",
           hdr_bytes / 1024U, pool_bytes / 1024U, (hdr_bytes + pool_bytes) / 1024U);
    printf(" Optional Aux VRAM Buffers: Locks=%zu KiB + PatchBuf=%zu KiB (Total=%zu KiB vs %zu KiB Dense+Locks)\n",
           lock_bytes / 1024U, patch_buf_bytes / 1024U,
           (hdr_bytes + pool_bytes + lock_bytes + patch_buf_bytes) / 1024U,
           (raw_bytes + lock_bytes) / 1024U);
    printf(" 60-Frame Dense PCIe H2D  : %" PRId64 ".%02" PRId64 " ms (Measured Hardware Event)\n",
           ms_dense_x100 / 100, ms_dense_x100 % 100);
    printf(" 60-Frame V-PACK H2D+GPU  : %" PRId64 ".%02" PRId64 " ms (%" PRId64 ".%02" PRId64 "x measured hardware speedup)\n",
           ms_vpack_x100 / 100, ms_vpack_x100 % 100, speedup_x100 / 100, speedup_x100 % 100);
    printf(" Bit-Exact VRAM CRC32     : Host=0x%08X | GPU=0x%08X -> %s\n",
           crc_host, crc_vram, (crc_host == crc_vram) ? "PASS [100% BIT-EXACT]" : "FAIL");
    printf("==============================================================================\n");

    gpuEventDestroy(ev_start);
    gpuEventDestroy(ev_stop);
    gpuFree(d_patches);
    gpuFree(d_pool);
    gpuFree(d_locks);
    gpuFree(d_headers);
    gpuFree(d_dense);
    gpuHostFree(h_pinned_patches);
    gpuHostFree(h_pinned_dense);
    exc_arena_free(&arena);
    exc_aligned_free64(h_locks);
    exc_aligned_free64(h_gpu_verify);
    free(dyn_idx);
    return (crc_host == crc_vram) ? 0 : 2;
}
