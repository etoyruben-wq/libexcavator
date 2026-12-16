/*
 * libexcavator.c (v1.1.1 Final Hardened)
 * Zero-Float C11 Implementation of V-PACK Sparse State & PCIe H2D Patch Streamer
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif

#include "libexcavator.h"
#include <stdlib.h>
#include <string.h>

void *exc_aligned_alloc64(size_t size_bytes) {
    if (size_bytes == 0) size_bytes = 64;
    if (size_bytes > (SIZE_MAX - 64U)) return NULL;
    size_t padded = (size_bytes + 63ULL) & ~((size_t)63ULL);
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
    return _aligned_malloc(padded, 64);
#else
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64, padded) != 0) {
        return NULL;
    }
    return ptr;
#endif
}

void exc_aligned_free64(void *ptr) {
    if (!ptr) return;
#if defined(_MSC_VER) || defined(__MINGW32__) || defined(__MINGW64__)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}

/* Compile-time immutable IEEE 802.3 CRC32 LUT in .rodata (100% Thread-Safe, 0 init races) */
static const uint32_t k_crc32_lut[256] = {
    0x00000000U, 0x77073096U, 0xEE0E612CU, 0x990951BAU, 0x076DC419U, 0x706AF48FU, 0xE963A535U, 0x9E6495A3U,
    0x0EDB8832U, 0x79DCB8A4U, 0xE0D5E91EU, 0x97D2D988U, 0x09B64C2BU, 0x7EB17CBDU, 0xE7B82D07U, 0x90BF1D91U,
    0x1DB71064U, 0x6AB020F2U, 0xF3B97148U, 0x84BE41DEU, 0x1ADAD47DU, 0x6DDDE4EBU, 0xF4D4B551U, 0x83D385C7U,
    0x136C9856U, 0x646BA8C0U, 0xFD62F97AU, 0x8A65C9ECU, 0x14015C4FU, 0x63066CD9U, 0xFA0F3D63U, 0x8D080DF5U,
    0x3B6E20C8U, 0x4C69105EU, 0xD56041E4U, 0xA2677172U, 0x3C03E4D1U, 0x4B04D447U, 0xD20D85FDU, 0xA50AB56BU,
    0x35B5A8FAU, 0x42B2986CU, 0xDBBBC9D6U, 0xACBCF940U, 0x32D86CE3U, 0x45DF5C75U, 0xDCD60DCFU, 0xABD13D59U,
    0x26D930ACU, 0x51DE003AU, 0xC8D75180U, 0xBFD06116U, 0x21B4F4B5U, 0x56B3C423U, 0xCFBA9599U, 0xB8BDA50FU,
    0x2802B89EU, 0x5F058808U, 0xC60CD9B2U, 0xB10BE924U, 0x2F6F7C87U, 0x58684C11U, 0xC1611DABU, 0xB6662D3DU,
    0x76DC4190U, 0x01DB7106U, 0x98D220BCU, 0xEFD5102AU, 0x71B18589U, 0x06B6B51FU, 0x9FBFE4A5U, 0xE8B8D433U,
    0x7807C9A2U, 0x0F00F934U, 0x9609A88EU, 0xE10E9818U, 0x7F6A0DBBU, 0x086D3D2DU, 0x91646C97U, 0xE6635C01U,
    0x6B6B51F4U, 0x1C6C6162U, 0x856530D8U, 0xF262004EU, 0x6C0695EDU, 0x1B01A57BU, 0x8208F4C1U, 0xF50FC457U,
    0x65B0D9C6U, 0x12B7E950U, 0x8BBEB8EAU, 0xFCB9887CU, 0x62DD1DDFU, 0x15DA2D49U, 0x8CD37CF3U, 0xFBD44C65U,
    0x4DB26158U, 0x3AB551CEU, 0xA3BC0074U, 0xD4BB30E2U, 0x4ADFA541U, 0x3DD895D7U, 0xA4D1C46DU, 0xD3D6F4FBU,
    0x4369E96AU, 0x346ED9FCU, 0xAD678846U, 0xDA60B8D0U, 0x44042D73U, 0x33031DE5U, 0xAA0A4C5FU, 0xDD0D7CC9U,
    0x5005713CU, 0x270241AAU, 0xBE0B1010U, 0xC90C2086U, 0x5768B525U, 0x206F85B3U, 0xB966D409U, 0xCE61E49FU,
    0x5EDEF90EU, 0x29D9C998U, 0xB0D09822U, 0xC7D7A8B4U, 0x59B33D17U, 0x2EB40D81U, 0xB7BD5C3BU, 0xC0BA6CADU,
    0xEDB88320U, 0x9ABFB3B6U, 0x03B6E20CU, 0x74B1D29AU, 0xEAD54739U, 0x9DD277AFU, 0x04DB2615U, 0x73DC1683U,
    0xE3630B12U, 0x94643B84U, 0x0D6D6A3EU, 0x7A6A5AA8U, 0xE40ECF0BU, 0x9309FF9DU, 0x0A00AE27U, 0x7D079EB1U,
    0xF00F9344U, 0x8708A3D2U, 0x1E01F268U, 0x6906C2FEU, 0xF762575DU, 0x806567CBU, 0x196C3671U, 0x6E6B06E7U,
    0xFED41B76U, 0x89D32BE0U, 0x10DA7A5AU, 0x67DD4ACCU, 0xF9B9DF6FU, 0x8EBEEFF9U, 0x17B7BE43U, 0x60B08ED5U,
    0xD6D6A3E8U, 0xA1D1937EU, 0x38D8C2C4U, 0x4FDFF252U, 0xD1BB67F1U, 0xA6BC5767U, 0x3FB506DDU, 0x48B2364BU,
    0xD80D2BDAU, 0xAF0A1B4CU, 0x36034AF6U, 0x41047A60U, 0xDF60EFC3U, 0xA867DF55U, 0x316E8EEFU, 0x4669BE79U,
    0xCB61B38CU, 0xBC66831AU, 0x256FD2A0U, 0x5268E236U, 0xCC0C7795U, 0xBB0B4703U, 0x220216B9U, 0x5505262FU,
    0xC5BA3BBEU, 0xB2BD0B28U, 0x2BB45A92U, 0x5CB36A04U, 0xC2D7FFA7U, 0xB5D0CF31U, 0x2CD99E8BU, 0x5BDEAE1DU,
    0x9B64C2B0U, 0xEC63F226U, 0x756AA39CU, 0x026D930AU, 0x9C0906A9U, 0xEB0E363FU, 0x72076785U, 0x05005713U,
    0x95BF4A82U, 0xE2B87A14U, 0x7BB12BAEU, 0x0CB61B38U, 0x92D28E9BU, 0xE5D5BE0DU, 0x7CDCEFB7U, 0x0BDBDF21U,
    0x86D3D2D4U, 0xF1D4E242U, 0x68DDB3F8U, 0x1FDA836EU, 0x81BE16CDU, 0xF6B9265BU, 0x6FB077E1U, 0x18B74777U,
    0x88085AE6U, 0xFF0F6A70U, 0x66063BCAU, 0x11010B5CU, 0x8F659EFFU, 0xF862AE69U, 0x616BFFD3U, 0x166CCF45U,
    0xA00AE278U, 0xD70DD2EEU, 0x4E048354U, 0x3903B3C2U, 0xA7672661U, 0xD06016F7U, 0x4969474DU, 0x3E6E77DBU,
    0xAED16A4AU, 0xD9D65ADCU, 0x40DF0B66U, 0x37D83BF0U, 0xA9BCAE53U, 0xDEBB9EC5U, 0x47B2CF7FU, 0x30B5FFE9U,
    0xBDBDF21CU, 0xCABAC28AU, 0x53B39330U, 0x24B4A3A6U, 0xBAD03605U, 0xCDD70693U, 0x54DE5729U, 0x23D967BFU,
    0xB3667A2EU, 0xC4614AB8U, 0x5D681B02U, 0x2A6F2B94U, 0xB40BBE37U, 0xC30C8EA1U, 0x5A05DF1BU, 0x2D02EF8DU
};

uint32_t exc_crc32_bytes(const void *data, size_t len) {
    if (!data && len > 0) return 0U;
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc = (crc >> 8) ^ k_crc32_lut[(crc ^ p[i]) & 0xFFU];
    }
    return ~crc;
}

int exc_arena_validate(const exc_vpack_arena_t *arena) {
    if (!arena || !arena->headers || !arena->payload_pool) {
        return EXC_ERR_NULL_PTR;
    }
    if (arena->total_nodes == 0U || (arena->total_nodes & 63U) != 0U) {
        return EXC_ERR_GEOMETRY;
    }
    if (arena->num_blocks != (arena->total_nodes >> 6)) {
        return EXC_ERR_GEOMETRY;
    }
    if (arena->pool_capacity == 0U || arena->pool_used > arena->pool_capacity) {
        return EXC_ERR_POOL_BOUNDS;
    }
    if ((((uintptr_t)arena->headers) & 63ULL) != 0ULL ||
        (((uintptr_t)arena->payload_pool) & 63ULL) != 0ULL) {
        return EXC_ERR_ALIGNMENT;
    }
    if (arena->lock_masks && ((((uintptr_t)arena->lock_masks) & 63ULL) != 0ULL)) {
        return EXC_ERR_ALIGNMENT;
    }

    uint32_t expected_offset = 0U;
    for (uint32_t blk = 0; blk < arena->num_blocks; ++blk) {
        const exc_block64_hdr_t *hdr = &arena->headers[blk];
        uint32_t actual_cnt = exc_popcnt64(hdr->active_mask64);
        if ((uint32_t)hdr->active_count != actual_cnt) {
            return EXC_ERR_HDR_COUNT_MISMATCH;
        }
        if (hdr->pool_offset != expected_offset) {
            return EXC_ERR_HDR_OFFSET_BOUNDS;
        }
        if (actual_cnt > (arena->pool_used - expected_offset)) {
            return EXC_ERR_HDR_OFFSET_BOUNDS;
        }
        expected_offset += actual_cnt;
    }

    if (expected_offset != arena->pool_used) {
        return EXC_ERR_POOL_BOUNDS;
    }
    return EXC_OK;
}

uint32_t exc_crc32_arena_logical(const exc_vpack_arena_t *arena) {
    if (!arena || !arena->headers || (arena->pool_used > 0 && !arena->payload_pool)) return 0U;
    uint32_t crc = 0xFFFFFFFFU;
    int16_t blk_vals[64];

    for (uint32_t blk = 0; blk < arena->num_blocks; ++blk) {
        const exc_block64_hdr_t *hdr = &arena->headers[blk];
        uint64_t mask = hdr->active_mask64;
        uint32_t pos  = hdr->pool_offset;

        if (mask == 0ULL) {
            memset(blk_vals, 0, sizeof(blk_vals));
        } else {
            for (uint32_t i = 0; i < 64; ++i) {
                if (((mask >> i) & 1ULL) != 0ULL && pos < arena->pool_used) {
                    blk_vals[i] = arena->payload_pool[pos++];
                } else {
                    blk_vals[i] = 0;
                }
            }
        }
        const uint8_t *p = (const uint8_t *)blk_vals;
        for (size_t k = 0; k < sizeof(blk_vals); ++k) {
            crc = (crc >> 8) ^ k_crc32_lut[(crc ^ p[k]) & 0xFFU];
        }
    }
    return ~crc;
}

int exc_arena_pack_raw(exc_vpack_arena_t *arena,
                       const int16_t *raw_q14,
                       const uint64_t *lock_masks,
                       uint32_t total_nodes) {
    if (!arena || !raw_q14 || (total_nodes == 0) || ((total_nodes & 63U) != 0U)) {
        return EXC_ERR_GEOMETRY;
    }
    memset(arena, 0, sizeof(*arena));
    uint32_t num_blocks = total_nodes >> 6;

    uint32_t total_active = 0;
    for (uint32_t i = 0; i < total_nodes; ++i) {
        if (raw_q14[i] != 0) {
            total_active++;
        }
    }

    exc_block64_hdr_t *headers = (exc_block64_hdr_t *)exc_aligned_alloc64(
        (size_t)num_blocks * sizeof(exc_block64_hdr_t)
    );
    if (!headers) return EXC_ERR_NULL_PTR;

    uint64_t *locks_copy = NULL;
    if (lock_masks) {
        locks_copy = (uint64_t *)exc_aligned_alloc64((size_t)num_blocks * sizeof(uint64_t));
        if (!locks_copy) {
            exc_aligned_free64(headers);
            return EXC_ERR_NULL_PTR;
        }
        memcpy(locks_copy, lock_masks, (size_t)num_blocks * sizeof(uint64_t));
    }

    uint32_t alloc_slots = (total_active > 0) ? total_active : 64U;
    int16_t *pool = (int16_t *)exc_aligned_alloc64((size_t)alloc_slots * sizeof(int16_t));
    if (!pool) {
        exc_aligned_free64(locks_copy);
        exc_aligned_free64(headers);
        return EXC_ERR_NULL_PTR;
    }
    memset(pool, 0, (size_t)alloc_slots * sizeof(int16_t));

    uint32_t write_pos = 0;
    for (uint32_t blk = 0; blk < num_blocks; ++blk) {
        uint64_t mask = 0ULL;
        uint32_t base = blk << 6;
        uint32_t blk_offset = write_pos;

        for (uint32_t bit = 0; bit < 64; ++bit) {
            int16_t v = raw_q14[base + bit];
            if (v != 0) {
                mask |= (1ULL << bit);
                pool[write_pos++] = v;
            }
        }
        headers[blk].active_mask64 = mask;
        headers[blk].pool_offset   = blk_offset;
        headers[blk].active_count  = (uint16_t)exc_popcnt64(mask);
        headers[blk].flags         = lock_masks ? 3U : 1U;
    }

    arena->total_nodes   = total_nodes;
    arena->num_blocks    = num_blocks;
    arena->pool_capacity = alloc_slots;
    arena->pool_used     = write_pos;
    arena->headers       = headers;
    arena->lock_masks    = locks_copy;
    arena->payload_pool  = pool;

    return EXC_OK;
}

void exc_arena_free(exc_vpack_arena_t *arena) {
    if (!arena) return;
    exc_aligned_free64(arena->headers);
    exc_aligned_free64(arena->lock_masks);
    exc_aligned_free64(arena->payload_pool);
    memset(arena, 0, sizeof(*arena));
}

void exc_arena_unpack_raw(const exc_vpack_arena_t *arena, int16_t *out_raw_q14) {
    if (!arena || !out_raw_q14 || !arena->headers || (arena->pool_used > 0 && !arena->payload_pool)) return;
    for (uint32_t blk = 0; blk < arena->num_blocks; ++blk) {
        const exc_block64_hdr_t *hdr = &arena->headers[blk];
        uint64_t mask = hdr->active_mask64;
        uint32_t pos  = hdr->pool_offset;
        uint32_t base = blk << 6;

        if (mask == 0ULL) {
            memset(&out_raw_q14[base], 0, 64 * sizeof(int16_t));
            continue;
        }
        for (uint32_t bit = 0; bit < 64; ++bit) {
            if (((mask >> bit) & 1ULL) != 0ULL && pos < arena->pool_used) {
                out_raw_q14[base + bit] = arena->payload_pool[pos++];
            } else {
                out_raw_q14[base + bit] = 0;
            }
        }
    }
}

uint32_t exc_arena_apply_active_patches(exc_vpack_arena_t *arena,
                                        const exc_frame_patch_t *patches,
                                        uint32_t num_patches,
                                        exc_patch_stats_t *out_stats) {
    exc_patch_stats_t st = {0U, 0U, 0U, 0U};
    if (!arena || !arena->headers || !arena->payload_pool || (!patches && num_patches > 0)) {
        if (out_stats) *out_stats = st;
        return 0U;
    }

    const uint32_t total_nodes = arena->total_nodes;
    const uint32_t num_blocks  = arena->num_blocks;
    const uint32_t pool_used   = arena->pool_used;
    const uint64_t *lmasks     = arena->lock_masks;

    for (uint32_t i = 0; i < num_patches; ++i) {
        uint32_t idx = patches[i].node_idx;
        if (idx >= total_nodes) {
            st.skipped_oob++;
            continue;
        }

        uint32_t blk = idx >> 6;
        if (blk >= num_blocks) {
            st.skipped_oob++;
            continue;
        }
        uint32_t bit = idx & 63U;
        uint64_t m   = 1ULL << bit;

        if (lmasks && ((lmasks[blk] & m) != 0ULL)) {
            st.skipped_locked++;
            continue;
        }

        const exc_block64_hdr_t *hdr = &arena->headers[blk];
        uint64_t amask = hdr->active_mask64;
        if (((amask & m) == 0ULL) || (patches[i].new_val_q14 == 0)) {
            st.skipped_topology++;
            continue;
        }

        uint32_t rank = exc_popcnt64(amask & (m - 1ULL));
        if (hdr->pool_offset > pool_used || rank >= (pool_used - hdr->pool_offset)) {
            st.skipped_oob++;
            continue;
        }

        arena->payload_pool[hdr->pool_offset + rank] = patches[i].new_val_q14;
        st.applied++;
    }

    if (out_stats) *out_stats = st;
    return st.applied;
}

int64_t exc_arena_energy_sum(const exc_vpack_arena_t *arena) {
    if (!arena || !arena->payload_pool) return 0;
    int64_t acc = 0;
    const int16_t *pool = arena->payload_pool;
    uint32_t n = arena->pool_used;
    for (uint32_t i = 0; i < n; ++i) {
        int32_t v = (int32_t)pool[i];
        acc += (int64_t)((v >= 0) ? v : -v);
    }
    return acc;
}

size_t exc_arena_core_bytes(const exc_vpack_arena_t *arena) {
    if (!arena) return 0;
    return ((size_t)arena->num_blocks * sizeof(exc_block64_hdr_t)) +
           ((size_t)arena->pool_used * sizeof(int16_t));
}

size_t exc_arena_total_bytes(const exc_vpack_arena_t *arena) {
    if (!arena) return 0;
    size_t total = exc_arena_core_bytes(arena);
    if (arena->lock_masks) {
        total += (size_t)arena->num_blocks * sizeof(uint64_t);
    }
    return total;
}
