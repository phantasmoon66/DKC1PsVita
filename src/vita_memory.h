#ifndef DKC1_VITA_MEMORY_H
#define DKC1_VITA_MEMORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct VitaMemBlock {
    int      uid;
    void    *base;
    uint32_t size;
    uint32_t usse_offset;
    bool     is_cdram;
    bool     mapped_gxm;
    bool     mapped_vertex_usse;
    bool     mapped_fragment_usse;
} VitaMemBlock;

typedef struct VitaMemoryStats {
    bool     dmr_active;
    int      dmr_return_code;
    uint64_t free_user_bytes;
    uint64_t free_cdram_bytes;
    uint64_t free_phycont_bytes;
    uint64_t tracked_ram_bytes;
    uint64_t peak_ram_bytes;
    uint64_t tracked_vmem_bytes;
    uint64_t peak_vmem_bytes;
    uint64_t ram_budget_bytes;
    uint64_t vmem_budget_bytes;
} VitaMemoryStats;

/* Call once at very start of main() before large allocations.
 * Probes DMR via sceAppMgrGrowMemory() with graceful fallback if absent. */
void vita_memory_init(void);

/* Allocate 256 KiB-aligned CDRAM (VMEM) block and map for sceGxm RW. */
bool vita_vmem_alloc(uint32_t size_bytes, const char *name, VitaMemBlock *out_blk);
void vita_vmem_free(VitaMemBlock *blk);

/* Allocate 4 KiB-aligned LPDDR USER_RW (or UNCACHED) block and map for sceGxm. */
bool vita_gpu_lpddr_alloc(uint32_t size_bytes, bool uncached, bool gpu_rw,
                          const char *name, VitaMemBlock *out_blk);
void vita_gpu_lpddr_free(VitaMemBlock *blk);

/* Allocate 4 KiB-aligned USSE shader buffer mapped for vertex or fragment USSE. */
bool vita_usse_alloc(uint32_t size_bytes, bool is_fragment,
                     const char *name, VitaMemBlock *out_blk);
void vita_usse_free(VitaMemBlock *blk);

/* Track host/heap RAM allocations (ROM, PPU buffers, capture buffers). */
void vita_memory_note_ram_alloc(uint64_t bytes);
void vita_memory_note_ram_free(uint64_t bytes);

/* Refresh and retrieve current + peak RAM/VMEM stats vs 381 MiB / 112 MiB budgets. */
void vita_memory_get_stats(VitaMemoryStats *out_stats);
void vita_memory_log_telemetry(const char *phase);

#endif /* DKC1_VITA_MEMORY_H */
