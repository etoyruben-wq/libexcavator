/*
 * libexcavator.h (v1.1.1 Final Hardened Public Release)
 * Cross-platform Zero-Float Q2.14 V-PACK Sparse State & H2D Frame Patch Streamer
 *
 * Scope & License:
 *   MIT License applies strictly and exclusively to the files distributed in this
 *   public base-layer archive (static-topology V-PACK). Separate proprietary R&D
 *   extensions are NOT included in or licensed by this package.
 */

#ifndef LIBEXCAVATOR_H
#define LIBEXCAVATOR_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Strict 16-byte & 64-byte Cache-Line Alignment Macros --- */
#if defined(_MSC_VER)
  #define EXC_ALIGN16 __declspec(align(16))
  #define EXC_ALIGN64 __declspec(align(64))
#else
  #define EXC_ALIGN16 __attribute__((aligned(16)))
  #define EXC_ALIGN64 __attribute__((aligned(64)))
#endif

/*
 * Population Count Wrapper (POPCNT64):
 * Uses hardware POPCNT instructions where supported by the target ISA/compiler,
 * with a deterministic portable integer fallback otherwise.
 */
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_ARM64))
  #include <intrin.h>
  static inline uint32_t exc_popcnt64(uint64_t x) {
  #if defined(_M_ARM64)
      uint64_t c = x - ((x >> 1) & 0x5555555555555555ULL);
      c = (c & 0x3333333333333333ULL) + ((c >> 2) & 0x3333333333333333ULL);
      c = (c + (c >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
      return (uint32_t)((c * 0x0101010101010101ULL) >> 56);
  #else
      return (uint32_t)__popcnt64(x);
  #endif
  }
#elif defined(__GNUC__) || defined(__clang__)
  static inline uint32_t exc_popcnt64(uint64_t x) {
      return (uint32_t)__builtin_popcountll(x);
  }
#else
  static inline uint32_t exc_popcnt64(uint64_t x) {
      uint64_t c = x - ((x >> 1) & 0x5555555555555555ULL);
      c = (c & 0x3333333333333333ULL) + ((c >> 2) & 0x3333333333333333ULL);
      c = (c + (c >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
      return (uint32_t)((c * 0x0101010101010101ULL) >> 56);
  }
#endif

/* --- Q2.14 Fixed-Point Constants (Zero-Float Invariant) --- */
#define EXC_Q14_ONE   ((int16_t)16384)
#define EXC_Q14_MAX   ((int16_t)32767)
#define EXC_Q14_MIN   ((int16_t)-32768)

/* --- Structural Validation Return Codes --- */
#define EXC_OK                     0
#define EXC_ERR_NULL_PTR          -1
#define EXC_ERR_GEOMETRY          -2
#define EXC_ERR_POOL_BOUNDS       -3
#define EXC_ERR_ALIGNMENT         -4
#define EXC_ERR_HDR_COUNT_MISMATCH -5
#define EXC_ERR_HDR_OFFSET_BOUNDS -6

static inline int16_t exc_clamp_q14_i32(int32_t v) {
    if (v > (int32_t)EXC_Q14_MAX) return EXC_Q14_MAX;
    if (v < (int32_t)EXC_Q14_MIN) return EXC_Q14_MIN;
    return (int16_t)v;
}

/*
 * V-PACK 64-Node Block Header: Strictly 16 bytes (0 padding bits).
 * 4 headers == 64 bytes (1 standard CPU cache line / coalesced GPU sector).
 */
typedef struct EXC_ALIGN16 exc_block64_hdr_s {
    uint64_t active_mask64;     /* [0..7]   1-bit per non-zero Q2.14 cell in 64-cell block */
    uint32_t pool_offset;       /* [8..11]  Base index inside packed int16_t payload pool */
    uint16_t active_count;      /* [12..13] POPCNT(active_mask64) (0..64) */
    uint16_t flags;             /* [14..15] Format & block flags */
} exc_block64_hdr_t;

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(exc_block64_hdr_t) == 16, "exc_block64_hdr_t MUST be 16 bytes");
#endif

/*
 * H2D Frame Patch Packet (8 bytes, tightly packed, 0 padding waste)
 */
typedef struct exc_frame_patch_s {
    uint32_t node_idx;          /* Global cell index (0 .. total_nodes - 1) */
    int16_t  new_val_q14;       /* Updated non-zero Q2.14 fixed-point state */
    uint16_t tag;               /* Material / entity channel tag */
} exc_frame_patch_t;

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(exc_frame_patch_t) == 8, "exc_frame_patch_t MUST be 8 bytes");
#endif

/*
 * V-PACK Sparse Arena Container
 */
typedef struct EXC_ALIGN64 exc_vpack_arena_s {
    uint32_t           total_nodes;      /* Multiple of 64 */
    uint32_t           num_blocks;       /* total_nodes / 64 */
    uint32_t           pool_capacity;    /* Allocated int16_t slots in payload_pool */
    uint32_t           pool_used;        /* Active non-zero int16_t slots */
    exc_block64_hdr_t *headers;          /* 64-byte base aligned array (16B * num_blocks) */
    uint64_t          *lock_masks;       /* Optional static protection masks (8B * num_blocks, or NULL) */
    int16_t           *payload_pool;     /* 64-byte base aligned packed non-zero Q2.14 values */
} exc_vpack_arena_t;

/* Detailed patch accounting structure */
typedef struct exc_patch_stats_s {
    uint32_t applied;
    uint32_t skipped_locked;
    uint32_t skipped_topology;
    uint32_t skipped_oob;
} exc_patch_stats_t;

/* --- Core API --- */
void    *exc_aligned_alloc64(size_t size_bytes);
void     exc_aligned_free64(void *ptr);

/* 100% Thread-Safe, Lock-Free, Compile-Time LUT CRC32 (IEEE 802.3) */
uint32_t exc_crc32_bytes(const void *data, size_t len);
uint32_t exc_crc32_arena_logical(const exc_vpack_arena_t *arena);

int      exc_arena_pack_raw(exc_vpack_arena_t *arena,
                            const int16_t *raw_q14,
                            const uint64_t *lock_masks,
                            uint32_t total_nodes);

/*
 * Deep structural integrity check for externally loaded or untrusted arenas:
 * Verifies pointer validity, 64B base alignment, total_nodes == num_blocks * 64,
 * pool_used <= pool_capacity, active_count == POPCNT(active_mask64), and monotonic
 * non-overlapping pool_offset ranges across all blocks. Returns EXC_OK (0) on pass.
 */
int      exc_arena_validate(const exc_vpack_arena_t *arena);

void     exc_arena_free(exc_vpack_arena_t *arena);

/* Null-safe & Bounds-checked O(1) Random-Access Read via POPCNT64 */
static inline int16_t exc_arena_read_cell(const exc_vpack_arena_t *arena, uint32_t node_idx) {
    if (!arena || !arena->headers || !arena->payload_pool || node_idx >= arena->total_nodes) {
        return 0;
    }
    uint32_t blk_idx = node_idx >> 6;
    if (blk_idx >= arena->num_blocks) {
        return 0;
    }
    uint32_t bit_idx = node_idx & 63U;
    uint64_t bit     = 1ULL << bit_idx;
    const exc_block64_hdr_t *hdr = &arena->headers[blk_idx];

    if ((hdr->active_mask64 & bit) == 0ULL) {
        return 0;
    }
    uint32_t rank = exc_popcnt64(hdr->active_mask64 & (bit - 1ULL));
    if (hdr->pool_offset > arena->pool_used || rank >= (arena->pool_used - hdr->pool_offset)) {
        return 0;
    }
    return arena->payload_pool[hdr->pool_offset + rank];
}

void     exc_arena_unpack_raw(const exc_vpack_arena_t *arena, int16_t *out_raw_q14);

/* Null-safe & Bounds-checked O(1) In-Place Active Cell Patching */
uint32_t exc_arena_apply_active_patches(exc_vpack_arena_t *arena,
                                        const exc_frame_patch_t *patches,
                                        uint32_t num_patches,
                                        exc_patch_stats_t *out_stats);

int64_t  exc_arena_energy_sum(const exc_vpack_arena_t *arena);

/* Core V-PACK footprint: headers + active payload pool (excludes optional lock_masks) */
size_t   exc_arena_core_bytes(const exc_vpack_arena_t *arena);

/* Total allocated arena footprint: headers + active payload pool + lock_masks (if present) */
size_t   exc_arena_total_bytes(const exc_vpack_arena_t *arena);

#ifdef __cplusplus
}
#endif

#endif /* LIBEXCAVATOR_H */
