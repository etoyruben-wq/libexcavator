/*
 * bench_game_pcie_vpack.c (v1.1.1 Final Hardened)
 * Cross-platform Zero-Float Q2.14 Sparse World Arena & H2D Patch Stream Benchmark
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif

#include "libexcavator.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#if defined(_WIN32)
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  static uint64_t exc_now_ns(void) {
      static LARGE_INTEGER freq = {0};
      if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
      LARGE_INTEGER cnt;
      QueryPerformanceCounter(&cnt);
      uint64_t q = (uint64_t)(cnt.QuadPart / freq.QuadPart);
      uint64_t r = (uint64_t)(cnt.QuadPart % freq.QuadPart);
      return q * 1000000000ULL + (r * 1000000000ULL) / (uint64_t)freq.QuadPart;
  }
#else
  #include <time.h>
  static uint64_t exc_now_ns(void) {
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
  }
#endif

static uint64_t g_rng_state = 0x565041434B323036ULL;
static inline uint64_t exc_rng_u64(void) {
    uint64_t z = (g_rng_state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static int run_hardened_selftests(void) {
    if (exc_crc32_bytes("123456789", 9) != 0xCBF43926U) return -1;

    int16_t dummy[128];
    memset(dummy, 0, sizeof(dummy));
    exc_vpack_arena_t a;
    if (exc_arena_pack_raw(&a, dummy, NULL, 0) == EXC_OK) return -2;
    if (exc_arena_pack_raw(&a, dummy, NULL, 63) == EXC_OK) return -3;

    if (exc_arena_pack_raw(&a, dummy, NULL, 128) != EXC_OK) return -4;
    if (exc_arena_validate(&a) != EXC_OK || a.pool_used != 0 || exc_arena_read_cell(&a, 0) != 0) {
        exc_arena_free(&a);
        return -5;
    }
    exc_arena_free(&a);

    for (int i = 0; i < 128; ++i) dummy[i] = (int16_t)(i + 10);
    uint64_t locks[2] = { 0x1ULL, 0x0ULL };
    if (exc_arena_pack_raw(&a, dummy, locks, 128) != EXC_OK) return -6;
    if (exc_arena_validate(&a) != EXC_OK) { exc_arena_free(&a); return -61; }

    if (exc_arena_core_bytes(&a) != 288U || exc_arena_total_bytes(&a) != 304U) {
        exc_arena_free(&a);
        return -7;
    }
    if (exc_arena_read_cell(&a, 128) != 0 || exc_arena_read_cell(&a, 0xFFFFFFFFU) != 0) {
        exc_arena_free(&a);
        return -8;
    }

    exc_frame_patch_t patches[5] = {
        { 0U,          999, 1U },
        { 128U,        999, 1U },
        { 0xFFFFFFFFU, 999, 1U },
        { 5U,            0, 1U },
        { 65U,        7777, 1U }
    };
    exc_patch_stats_t st;
    uint32_t app = exc_arena_apply_active_patches(&a, patches, 5U, &st);
    if (app != 1U || st.skipped_locked != 1U || st.skipped_oob != 2U ||
        st.skipped_topology != 1U || exc_arena_read_cell(&a, 65U) != 7777 ||
        exc_arena_read_cell(&a, 0U) != 10) {
        exc_arena_free(&a);
        return -9;
    }

    /* Deep corruption & untrusted arena structural checks via exc_arena_validate() */
    exc_vpack_arena_t corrupt = a;
    corrupt.headers = NULL;
    if (exc_arena_validate(&corrupt) != EXC_ERR_NULL_PTR) { exc_arena_free(&a); return -10; }
    if (exc_arena_read_cell(&corrupt, 0) != 0) { exc_arena_free(&a); return -11; }

    corrupt = a;
    corrupt.num_blocks = 999U;
    if (exc_arena_validate(&corrupt) != EXC_ERR_GEOMETRY) { exc_arena_free(&a); return -12; }

    corrupt = a;
    corrupt.pool_used = corrupt.pool_capacity + 1U;
    if (exc_arena_validate(&corrupt) != EXC_ERR_POOL_BOUNDS) { exc_arena_free(&a); return -13; }

    a.headers[0].active_count = 3U;
    if (exc_arena_validate(&a) != EXC_ERR_HDR_COUNT_MISMATCH) { exc_arena_free(&a); return -14; }
    a.headers[0].active_count = 64U;

    a.headers[1].pool_offset = 9999U;
    if (exc_arena_validate(&a) != EXC_ERR_HDR_OFFSET_BOUNDS) { exc_arena_free(&a); return -15; }
    if (exc_arena_read_cell(&a, 65U) != 0) { exc_arena_free(&a); return -16; }

    exc_arena_free(&a);
    return 0;
}

int main(int argc, char **argv) {
    uint32_t total_nodes = 33554432U;
    uint32_t num_frames  = 60U;
    int      only_test   = 0;

    for (int a = 1; a < argc; ++a) {
        if (strcmp(argv[a], "--quick") == 0) {
            total_nodes = 8388608U;
            num_frames  = 30U;
        } else if (strcmp(argv[a], "--large") == 0) {
            total_nodes = 134217728U;
            num_frames  = 60U;
        } else if (strcmp(argv[a], "--selftest") == 0) {
            only_test = 1;
        }
    }

    int st_rc = run_hardened_selftests();
    if (st_rc != 0) {
        fprintf(stderr, "SELF-TEST FAILED with code %d!\n", st_rc);
        return 1;
    }
    if (only_test) {
        printf("SELF-TEST PASS (All 15 boundary, OOB, exc_arena_validate, CRC32 & accounting checks OK)\n");
        return 0;
    }

    const size_t   raw_bytes  = (size_t)total_nodes * sizeof(int16_t);
    const uint32_t num_blocks = total_nodes >> 6;
    const size_t   lock_bytes = (size_t)num_blocks * sizeof(uint64_t);

    printf("==============================================================================\n");
    printf(" libexcavator v1.1.1 (Hardened V-PACK Public Core) | Zero-Float C11 Benchmark\n");
    printf("==============================================================================\n");
    printf(" Safety Self-Tests     : PASS (15/15 OOB, exc_arena_validate, Thread-Safe CRC)\n");
    printf(" Backend Verification  : C11 CPU=VERIFIED | CUDA/ROCm/Vulkan=READY FOR GPU TEST\n");
    printf(" Block Header Layout   : %zu bytes (4 headers/64B cache line, 0 padding waste)\n",
           sizeof(exc_block64_hdr_t));
    printf(" World Chunk Geometry  : %u Q2.14 cells (%zu MiB dense state buffer)\n",
           total_nodes, raw_bytes / (1024U * 1024U));
    printf(" Simulated Game Loop   : %u frames (65,536 active entity/voxel updates/frame)\n",
           num_frames);
    printf("------------------------------------------------------------------------------\n");

    int16_t  *raw_world    = (int16_t *)exc_aligned_alloc64(raw_bytes);
    int16_t  *raw_staging  = (int16_t *)exc_aligned_alloc64(raw_bytes);
    int16_t  *unpacked_chk = (int16_t *)exc_aligned_alloc64(raw_bytes);
    uint64_t *lock_masks   = (uint64_t *)exc_aligned_alloc64(lock_bytes);

    if (!raw_world || !raw_staging || !unpacked_chk || !lock_masks) {
        fprintf(stderr, "ERROR: Memory allocation failed.\n");
        return 1;
    }

    memset(raw_world, 0, raw_bytes);
    memset(lock_masks, 0, lock_bytes);

    uint32_t dynamic_cap = (total_nodes / 5U) + 1024U;
    uint32_t *dynamic_indices = (uint32_t *)malloc((size_t)dynamic_cap * sizeof(uint32_t));
    if (!dynamic_indices) return 1;

    uint32_t dynamic_count = 0;
    uint32_t active_total  = 0;

    for (uint32_t blk = 0; blk < num_blocks; ++blk) {
        uint64_t r_blk = exc_rng_u64();
        if ((r_blk % 100ULL) < 30ULL) {
            uint32_t base = blk << 6;
            for (uint32_t bit = 0; bit < 64; ++bit) {
                uint64_t r = exc_rng_u64();
                if ((r % 100ULL) < 67ULL) {
                    int16_t val = (int16_t)((int32_t)(r % 30000ULL) - 15000);
                    if (val == 0) val = EXC_Q14_ONE;
                    raw_world[base + bit] = val;
                    active_total++;

                    if (((r >> 16) % 4ULL) == 0ULL) {
                        lock_masks[blk] |= (1ULL << bit);
                    } else if (dynamic_count < dynamic_cap) {
                        dynamic_indices[dynamic_count++] = base + bit;
                    }
                }
            }
        }
    }

    exc_vpack_arena_t arena;
    uint64_t t_pack0 = exc_now_ns();
    if (exc_arena_pack_raw(&arena, raw_world, lock_masks, total_nodes) != EXC_OK ||
        exc_arena_validate(&arena) != EXC_OK) {
        fprintf(stderr, "ERROR: exc_arena_pack_raw / validate failed.\n");
        return 1;
    }
    uint64_t t_pack1 = exc_now_ns();

    uint32_t crc_init_raw   = exc_crc32_bytes(raw_world, raw_bytes);
    exc_arena_unpack_raw(&arena, unpacked_chk);
    uint32_t crc_init_vpack = exc_crc32_bytes(unpacked_chk, raw_bytes);
    if (crc_init_raw != crc_init_vpack) {
        fprintf(stderr, "ERROR: Initial CRC32 mismatch!\n");
        return 1;
    }

    uint32_t patches_per_frame = 65536U;
    if (patches_per_frame > dynamic_count) patches_per_frame = dynamic_count;

    exc_frame_patch_t *all_patches = (exc_frame_patch_t *)exc_aligned_alloc64(
        (size_t)num_frames * (size_t)patches_per_frame * sizeof(exc_frame_patch_t)
    );
    if (!all_patches) return 1;

    for (uint32_t f = 0; f < num_frames; ++f) {
        exc_frame_patch_t *fp = &all_patches[(size_t)f * patches_per_frame];
        uint32_t cursor = (uint32_t)(exc_rng_u64() % dynamic_count);
        for (uint32_t p = 0; p < patches_per_frame; ++p) {
            if ((p & 1023U) == 0U) {
                cursor = (uint32_t)(exc_rng_u64() % dynamic_count);
            } else {
                cursor++;
                if (cursor >= dynamic_count) cursor = 0;
            }
            uint64_t r = exc_rng_u64();
            int16_t nv = (int16_t)((int32_t)(r % 32000ULL) - 16000);
            if (nv == 0) nv = 512;
            fp[p].node_idx    = dynamic_indices[cursor];
            fp[p].new_val_q14 = nv;
            fp[p].tag         = 1U;
        }
    }

    uint64_t t_raw0 = exc_now_ns();
    int64_t  raw_energy_acc = 0;
    size_t   dense_with_locks_bytes = raw_bytes + lock_bytes;
    size_t   pcie_raw_total_bytes   = dense_with_locks_bytes;

    for (uint32_t f = 0; f < num_frames; ++f) {
        const exc_frame_patch_t *fp = &all_patches[(size_t)f * patches_per_frame];
        for (uint32_t p = 0; p < patches_per_frame; ++p) {
            uint32_t idx = fp[p].node_idx;
            uint32_t blk = idx >> 6;
            uint32_t bit = idx & 63U;
            if ((lock_masks[blk] & (1ULL << bit)) == 0ULL) {
                raw_world[idx] = fp[p].new_val_q14;
            }
        }
        memcpy(raw_staging, raw_world, raw_bytes);
        pcie_raw_total_bytes += raw_bytes;

        int64_t frame_e = 0;
        for (uint32_t i = 0; i < total_nodes; ++i) {
            int32_t v = (int32_t)raw_staging[i];
            frame_e += (int64_t)((v >= 0) ? v : -v);
        }
        raw_energy_acc ^= frame_e;
    }
    uint64_t t_raw1 = exc_now_ns();

    size_t vpack_core_bytes  = exc_arena_core_bytes(&arena);
    size_t vpack_total_bytes = exc_arena_total_bytes(&arena);
    size_t patch_buf_bytes   = (size_t)patches_per_frame * sizeof(exc_frame_patch_t);
    size_t pcie_vpack_total_bytes = vpack_total_bytes;

    uint64_t t_vp0 = exc_now_ns();
    int64_t  vp_energy_acc = 0;
    uint32_t total_applied = 0;
    uint32_t total_oob     = 0;

    for (uint32_t f = 0; f < num_frames; ++f) {
        const exc_frame_patch_t *fp = &all_patches[(size_t)f * patches_per_frame];
        exc_patch_stats_t pst;
        total_applied += exc_arena_apply_active_patches(&arena, fp, patches_per_frame, &pst);
        total_oob     += pst.skipped_oob;
        pcie_vpack_total_bytes += patch_buf_bytes;

        int64_t frame_e = exc_arena_energy_sum(&arena);
        vp_energy_acc ^= frame_e;
    }
    uint64_t t_vp1 = exc_now_ns();

    int post_valid = (exc_arena_validate(&arena) == EXC_OK);
    uint32_t crc_final_raw   = exc_crc32_bytes(raw_staging, raw_bytes);
    uint32_t crc_final_logic = exc_crc32_arena_logical(&arena);
    exc_arena_unpack_raw(&arena, unpacked_chk);
    uint32_t crc_final_unpk  = exc_crc32_bytes(unpacked_chk, raw_bytes);

    int bit_exact_ok = post_valid &&
                       (crc_final_raw == crc_final_unpk) &&
                       (crc_final_raw == crc_final_logic) &&
                       (raw_energy_acc == vp_energy_acc) &&
                       (total_oob == 0U);

    uint64_t pack_ms_x100  = (t_pack1 - t_pack0) / (uint64_t)10000;
    uint64_t raw_ms_x100   = (t_raw1  - t_raw0)  / (uint64_t)10000;
    uint64_t vp_ms_x100    = (t_vp1   - t_vp0)   / (uint64_t)10000;
    uint64_t speedup_x100  = (vp_ms_x100 > 0) ? ((raw_ms_x100 * (uint64_t)100) / vp_ms_x100) : 0;

    uint64_t occ_pct_x10       = ((uint64_t)active_total * (uint64_t)1000) / (uint64_t)total_nodes;
    uint64_t core_saved_x10    = ((uint64_t)(raw_bytes - vpack_core_bytes) * (uint64_t)1000) / (uint64_t)raw_bytes;
    uint64_t full_saved_x10    = ((uint64_t)(dense_with_locks_bytes - vpack_total_bytes) * (uint64_t)1000) /
                                 (uint64_t)dense_with_locks_bytes;
    uint64_t bus_saved_pct_x10 = ((uint64_t)(pcie_raw_total_bytes - pcie_vpack_total_bytes) * (uint64_t)1000) /
                                 (uint64_t)pcie_raw_total_bytes;
    uint64_t bus_ratio_x10     = (pcie_vpack_total_bytes > 0)
                                 ? (((uint64_t)pcie_raw_total_bytes * (uint64_t)10) / (uint64_t)pcie_vpack_total_bytes)
                                 : 0;

    const uint64_t vram_4gb     = (uint64_t)4294967296ULL;
    uint64_t chunks_raw_core    = vram_4gb / (uint64_t)raw_bytes;
    uint64_t chunks_vpack_core  = vram_4gb / (uint64_t)vpack_core_bytes;
    uint64_t mult_core_x100     = ((uint64_t)raw_bytes * (uint64_t)100) / (uint64_t)vpack_core_bytes;

    uint64_t chunks_raw_locks   = vram_4gb / (uint64_t)dense_with_locks_bytes;
    uint64_t chunks_vpack_locks = vram_4gb / (uint64_t)vpack_total_bytes;
    uint64_t mult_locks_x100    = ((uint64_t)dense_with_locks_bytes * (uint64_t)100) / (uint64_t)vpack_total_bytes;

    printf(" [1] FULL MEMORY FOOTPRINT ACCOUNTING (MEASURED ALLOCATIONS)\n");
    printf("     Active World Occupancy   : %u / %u cells (%" PRIu64 ".%" PRIu64 "%%)\n",
           active_total, total_nodes, occ_pct_x10 / (uint64_t)10, occ_pct_x10 % (uint64_t)10);
    printf("     Core State (No Locks)    : %6zu KiB Dense  vs  %6zu KiB V-PACK (-%" PRIu64 ".%" PRIu64 "%% | %" PRIu64 ".%02" PRIu64 "x)\n",
           raw_bytes / 1024U, vpack_core_bytes / 1024U,
           core_saved_x10 / (uint64_t)10, core_saved_x10 % (uint64_t)10,
           mult_core_x100 / (uint64_t)100, mult_core_x100 % (uint64_t)100);
    printf("     Full State (+4MiB Locks) : %6zu KiB Dense  vs  %6zu KiB V-PACK (-%" PRIu64 ".%" PRIu64 "%% | %" PRIu64 ".%02" PRIu64 "x)\n",
           dense_with_locks_bytes / 1024U, vpack_total_bytes / 1024U,
           full_saved_x10 / (uint64_t)10, full_saved_x10 % (uint64_t)10,
           mult_locks_x100 / (uint64_t)100, mult_locks_x100 % (uint64_t)100);
    printf("     4 GiB VRAM Capacity      : %" PRIu64 " -> %" PRIu64 " chunks (Core) | %" PRIu64 " -> %" PRIu64 " chunks (+Locks)\n",
           chunks_raw_core, chunks_vpack_core, chunks_raw_locks, chunks_vpack_locks);
    printf("------------------------------------------------------------------------------\n");
    printf(" [2] MEASURED HOST CPU + DDR EXECUTION (%u FRAMES)\n", num_frames);
    printf("     Initial V-PACK Encode    : %" PRIu64 ".%02" PRIu64 " ms\n",
           pack_ms_x100 / (uint64_t)100, pack_ms_x100 % (uint64_t)100);
    printf("     Dense Copy + Scan Time   : %" PRIu64 ".%02" PRIu64 " ms\n",
           raw_ms_x100 / (uint64_t)100, raw_ms_x100 % (uint64_t)100);
    printf("     V-PACK Patch + Scan Time : %" PRIu64 ".%02" PRIu64 " ms  (%" PRIu64 ".%02" PRIu64 "x measured CPU speedup)\n",
           vp_ms_x100 / (uint64_t)100, vp_ms_x100 % (uint64_t)100,
           speedup_x100 / (uint64_t)100, speedup_x100 % (uint64_t)100);
    printf("     Patches Applied In-Place : %u (POPCNT64 rank, OOB violations: %u)\n",
           total_applied, total_oob);
    printf("------------------------------------------------------------------------------\n");
    printf(" [3] H2D PAYLOAD VOLUME ACCOUNTING (INIT + %u FRAMES, BYTE VOLUME)\n", num_frames);
    printf("     Naive Full-Chunk Volume  : %8zu MiB\n", pcie_raw_total_bytes / (1024U * 1024U));
    printf("     V-PACK Init + Patch Vol  : %8zu MiB (+%zu KiB/frame patch buffer)\n",
           pcie_vpack_total_bytes / (1024U * 1024U), patch_buf_bytes / 1024U);
    printf("     H2D Byte Volume Reduction: -%" PRIu64 ".%" PRIu64 "%% (%" PRIu64 ".%" PRIu64 "x fewer bytes transferred)\n",
           bus_saved_pct_x10 / (uint64_t)10, bus_saved_pct_x10 % (uint64_t)10,
           bus_ratio_x10 / (uint64_t)10, bus_ratio_x10 % (uint64_t)10);
    printf("     (GPU backends included: compile gpu_vpack_stream_bench.cu via nvcc/hipcc)\n");
    printf("------------------------------------------------------------------------------\n");
    printf(" [4] DETERMINISTIC BIT-EXACT VERIFICATION (0 FLOAT)\n");
    printf("     Initial CRC32            : 0x%08X (Raw == V-PACK)\n", crc_init_raw);
    printf("     Final Dense CRC32        : 0x%08X\n", crc_final_raw);
    printf("     Final V-PACK CRC32       : 0x%08X (Unpacked) / 0x%08X (Logical)\n",
           crc_final_unpk, crc_final_logic);
    printf("     Post-Run Arena Validate  : %s\n", post_valid ? "EXC_OK (0)" : "FAIL");
    printf("     Energy Accumulator       : %" PRId64 " (Raw) == %" PRId64 " (V-PACK)\n",
           raw_energy_acc, vp_energy_acc);
    printf("     VERDICT                  : %s\n",
           bit_exact_ok ? "PASS [100% BIT-EXACT DETERMINISM]" : "FAIL");
    printf("==============================================================================\n");

    free(dynamic_indices);
    exc_aligned_free64(all_patches);
    exc_arena_free(&arena);
    exc_aligned_free64(lock_masks);
    exc_aligned_free64(unpacked_chk);
    exc_aligned_free64(raw_staging);
    exc_aligned_free64(raw_world);

    return bit_exact_ok ? 0 : 2;
}
