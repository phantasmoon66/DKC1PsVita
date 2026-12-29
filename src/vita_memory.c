#include "vita_memory.h"
#include "vita_log.h"
#include "vita_platform.h"

#include <string.h>

#ifdef __vita__
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/types.h>

/* Safe static newlib heap default without DMR (64 MiB); DMR grows MAIN pool further. */
unsigned int _newlib_heap_size_user = 64u * 1024u * 1024u;

/* sceAppMgrGrowMemory is exported by libSceAppMgr_stub.a (NID 0x842FCE8C)
 * but not declared in psp2/appmgr.h. */
extern int sceAppMgrGrowMemory(SceSize size, int killMiniApps);
#endif

static VitaMemoryStats g_mem_stats;

static uint32_t align_up_u32(uint32_t val, uint32_t align) {
    return (val + align - 1u) & ~(align - 1u);
}

void vita_memory_init(void) {
    memset(&g_mem_stats, 0, sizeof(g_mem_stats));
    g_mem_stats.ram_budget_bytes  = VITA_RAM_BUDGET_BYTES;
    g_mem_stats.vmem_budget_bytes = VITA_VMEM_BUDGET_BYTES;

#ifdef __vita__
    /* Probe DMR (Dynamic Memory Reallocator) to unlock up to 381 MiB MAIN RAM.
     * Request +125 MiB growth (matches GrapheneCt/DMR_Sample); negative return
     * means DMR is absent and we continue cleanly on stock RAM. */
    const SceSize grow_request = 125u * 1024u * 1024u;
    int rc = sceAppMgrGrowMemory(grow_request, 1);
    g_mem_stats.dmr_return_code = rc;
    g_mem_stats.dmr_active = (rc >= 0);

    SceKernelFreeMemorySizeInfo info;
    memset(&info, 0, sizeof(info));
    info.size = (int)sizeof(info);
    if (sceKernelGetFreeMemorySize(&info) >= 0) {
        g_mem_stats.free_user_bytes    = (uint64_t)(uint32_t)info.size_user;
        g_mem_stats.free_cdram_bytes   = (uint64_t)(uint32_t)info.size_cdram;
        g_mem_stats.free_phycont_bytes = (uint64_t)(uint32_t)info.size_phycont;
    }

    if (g_mem_stats.dmr_active) {
        vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_RAM, "dmr_grow_enabled",
                        "sceAppMgrGrowMemory(+125 MiB)=0x%08X free_user=%.2f MiB free_cdram=%.2f MiB budget=381/112 MiB",
                        (unsigned)rc,
                        (double)g_mem_stats.free_user_bytes / (1024.0 * 1024.0),
                        (double)g_mem_stats.free_cdram_bytes / (1024.0 * 1024.0));
    } else {
        vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_RAM, "dmr_unavailable_graceful_fallback",
                        "sceAppMgrGrowMemory returned 0x%08X (DMR plugin absent); continuing on standard heap, free_user=%.2f MiB free_cdram=%.2f MiB",
                        (unsigned)rc,
                        (double)g_mem_stats.free_user_bytes / (1024.0 * 1024.0),
                        (double)g_mem_stats.free_cdram_bytes / (1024.0 * 1024.0));
    }
#endif
}

bool vita_vmem_alloc(uint32_t size_bytes, const char *name, VitaMemBlock *out_blk) {
    if (!out_blk || size_bytes == 0) return false;
    memset(out_blk, 0, sizeof(*out_blk));
    out_blk->uid = -1;

#ifdef __vita__
    /* CDRAM requires 256 KiB alignment */
    uint32_t aligned = align_up_u32(size_bytes, 256u * 1024u);
    SceUID uid = sceKernelAllocMemBlock(name ? name : "dkc1_cdram",
                                        SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                                        aligned, NULL);
    if (uid < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_VMEM, "cdram_alloc_failed",
                        "name=%s size=%u rc=0x%08X peak_vmem=%.2f/112.00 MiB",
                        name ? name : "cdram", aligned, (unsigned)uid,
                        (double)g_mem_stats.peak_vmem_bytes / (1024.0 * 1024.0));
        return false;
    }

    void *base = NULL;
    int rc = sceKernelGetMemBlockBase(uid, &base);
    if (rc < 0 || !base) {
        sceKernelFreeMemBlock(uid);
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_VMEM, "cdram_get_base_failed",
                        "name=%s rc=0x%08X", name ? name : "cdram", (unsigned)rc);
        return false;
    }

    rc = sceGxmMapMemory(base, aligned, SCE_GXM_MEMORY_ATTRIB_RW);
    if (rc < 0) {
        sceKernelFreeMemBlock(uid);
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_VMEM, "cdram_gxm_map_failed",
                        "name=%s size=%u rc=0x%08X", name ? name : "cdram", aligned, (unsigned)rc);
        return false;
    }

    /* Verify via sceKernelGetMemBlockInfoByAddr (safe telemetry API) */
    SceKernelMemBlockInfo mb_info;
    memset(&mb_info, 0, sizeof(mb_info));
    mb_info.size = sizeof(mb_info);
    (void)sceKernelGetMemBlockInfoByAddr(base, &mb_info);

    out_blk->uid        = uid;
    out_blk->base       = base;
    out_blk->size       = aligned;
    out_blk->is_cdram   = true;
    out_blk->mapped_gxm = true;

    g_mem_stats.tracked_vmem_bytes += aligned;
    if (g_mem_stats.tracked_vmem_bytes > g_mem_stats.peak_vmem_bytes) {
        g_mem_stats.peak_vmem_bytes = g_mem_stats.tracked_vmem_bytes;
    }
    return true;
#else
    (void)name;
    out_blk->size = align_up_u32(size_bytes, 256u * 1024u);
    out_blk->is_cdram = true;
    g_mem_stats.tracked_vmem_bytes += out_blk->size;
    if (g_mem_stats.tracked_vmem_bytes > g_mem_stats.peak_vmem_bytes) {
        g_mem_stats.peak_vmem_bytes = g_mem_stats.tracked_vmem_bytes;
    }
    return true;
#endif
}

void vita_vmem_free(VitaMemBlock *blk) {
    if (!blk || blk->size == 0) return;
#ifdef __vita__
    if (blk->mapped_gxm && blk->base) {
        sceGxmUnmapMemory(blk->base);
    }
    if (blk->uid >= 0) {
        sceKernelFreeMemBlock(blk->uid);
    }
#endif
    if (g_mem_stats.tracked_vmem_bytes >= blk->size) {
        g_mem_stats.tracked_vmem_bytes -= blk->size;
    }
    memset(blk, 0, sizeof(*blk));
    blk->uid = -1;
}

bool vita_gpu_lpddr_alloc(uint32_t size_bytes, bool uncached, bool gpu_rw,
                          const char *name, VitaMemBlock *out_blk) {
    if (!out_blk || size_bytes == 0) return false;
    memset(out_blk, 0, sizeof(*out_blk));
    out_blk->uid = -1;

#ifdef __vita__
    uint32_t aligned = align_up_u32(size_bytes, 4096u);
    SceKernelMemBlockType mtype = uncached
        ? SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE
        : SCE_KERNEL_MEMBLOCK_TYPE_USER_RW;
    SceUID uid = sceKernelAllocMemBlock(name ? name : "dkc1_lpddr", mtype, aligned, NULL);
    if (uid < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_RAM, "lpddr_alloc_failed",
                        "name=%s size=%u rc=0x%08X", name ? name : "lpddr", aligned, (unsigned)uid);
        return false;
    }

    void *base = NULL;
    if (sceKernelGetMemBlockBase(uid, &base) < 0 || !base) {
        sceKernelFreeMemBlock(uid);
        return false;
    }

    int rc = sceGxmMapMemory(base, aligned,
                             gpu_rw ? SCE_GXM_MEMORY_ATTRIB_RW : SCE_GXM_MEMORY_ATTRIB_READ);
    if (rc < 0) {
        sceKernelFreeMemBlock(uid);
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_RAM, "lpddr_gxm_map_failed",
                        "name=%s size=%u rc=0x%08X", name ? name : "lpddr", aligned, (unsigned)rc);
        return false;
    }

    out_blk->uid        = uid;
    out_blk->base       = base;
    out_blk->size       = aligned;
    out_blk->is_cdram   = false;
    out_blk->mapped_gxm = true;

    vita_memory_note_ram_alloc(aligned);
    return true;
#else
    (void)uncached; (void)gpu_rw; (void)name;
    out_blk->size = align_up_u32(size_bytes, 4096u);
    vita_memory_note_ram_alloc(out_blk->size);
    return true;
#endif
}

void vita_gpu_lpddr_free(VitaMemBlock *blk) {
    if (!blk || blk->size == 0) return;
#ifdef __vita__
    if (blk->mapped_gxm && blk->base) {
        sceGxmUnmapMemory(blk->base);
    }
    if (blk->uid >= 0) {
        sceKernelFreeMemBlock(blk->uid);
    }
#endif
    vita_memory_note_ram_free(blk->size);
    memset(blk, 0, sizeof(*blk));
    blk->uid = -1;
}

bool vita_usse_alloc(uint32_t size_bytes, bool is_fragment,
                     const char *name, VitaMemBlock *out_blk) {
    if (!out_blk || size_bytes == 0) return false;
    memset(out_blk, 0, sizeof(*out_blk));
    out_blk->uid = -1;

#ifdef __vita__
    uint32_t aligned = align_up_u32(size_bytes, 4096u);
    SceUID uid = sceKernelAllocMemBlock(name ? name : "dkc1_usse",
                                        SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                        aligned, NULL);
    if (uid < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_RAM, "usse_alloc_failed",
                        "name=%s size=%u rc=0x%08X", name ? name : "usse", aligned, (unsigned)uid);
        return false;
    }

    void *base = NULL;
    if (sceKernelGetMemBlockBase(uid, &base) < 0 || !base) {
        sceKernelFreeMemBlock(uid);
        return false;
    }

    unsigned int usse_offset = 0;
    int rc = is_fragment
        ? sceGxmMapFragmentUsseMemory(base, aligned, &usse_offset)
        : sceGxmMapVertexUsseMemory(base, aligned, &usse_offset);
    if (rc < 0) {
        sceKernelFreeMemBlock(uid);
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "usse_map_failed",
                        "name=%s size=%u rc=0x%08X", name ? name : "usse", aligned, (unsigned)rc);
        return false;
    }

    out_blk->uid                  = uid;
    out_blk->base                 = base;
    out_blk->size                 = aligned;
    out_blk->usse_offset          = usse_offset;
    out_blk->mapped_fragment_usse = is_fragment;
    out_blk->mapped_vertex_usse   = !is_fragment;

    vita_memory_note_ram_alloc(aligned);
    return true;
#else
    (void)is_fragment; (void)name;
    out_blk->size = align_up_u32(size_bytes, 4096u);
    vita_memory_note_ram_alloc(out_blk->size);
    return true;
#endif
}

void vita_usse_free(VitaMemBlock *blk) {
    if (!blk || blk->size == 0) return;
#ifdef __vita__
    if (blk->mapped_fragment_usse && blk->base) {
        sceGxmUnmapFragmentUsseMemory(blk->base);
    } else if (blk->mapped_vertex_usse && blk->base) {
        sceGxmUnmapVertexUsseMemory(blk->base);
    }
    if (blk->uid >= 0) {
        sceKernelFreeMemBlock(blk->uid);
    }
#endif
    vita_memory_note_ram_free(blk->size);
    memset(blk, 0, sizeof(*blk));
    blk->uid = -1;
}

void vita_memory_note_ram_alloc(uint64_t bytes) {
    g_mem_stats.tracked_ram_bytes += bytes;
    if (g_mem_stats.tracked_ram_bytes > g_mem_stats.peak_ram_bytes) {
        g_mem_stats.peak_ram_bytes = g_mem_stats.tracked_ram_bytes;
    }
}

void vita_memory_note_ram_free(uint64_t bytes) {
    if (g_mem_stats.tracked_ram_bytes >= bytes) {
        g_mem_stats.tracked_ram_bytes -= bytes;
    } else {
        g_mem_stats.tracked_ram_bytes = 0;
    }
}

void vita_memory_get_stats(VitaMemoryStats *out_stats) {
    if (!out_stats) return;
#ifdef __vita__
    SceKernelFreeMemorySizeInfo info;
    memset(&info, 0, sizeof(info));
    info.size = (int)sizeof(info);
    if (sceKernelGetFreeMemorySize(&info) >= 0) {
        g_mem_stats.free_user_bytes    = (uint64_t)(uint32_t)info.size_user;
        g_mem_stats.free_cdram_bytes   = (uint64_t)(uint32_t)info.size_cdram;
        g_mem_stats.free_phycont_bytes = (uint64_t)(uint32_t)info.size_phycont;
    }
#endif
    *out_stats = g_mem_stats;
}

void vita_memory_log_telemetry(const char *phase) {
    VitaMemoryStats s;
    vita_memory_get_stats(&s);
    const double peak_ram_mib  = (double)s.peak_ram_bytes  / (1024.0 * 1024.0);
    const double peak_vmem_mib = (double)s.peak_vmem_bytes / (1024.0 * 1024.0);
    const double free_ram_mib  = (double)s.free_user_bytes / (1024.0 * 1024.0);
    const double free_vmem_mib = (double)s.free_cdram_bytes / (1024.0 * 1024.0);

    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_RAM, "memory_budget_telemetry",
                    "phase=%s dmr=%s peak_ram=%.2f/381.00 MiB free_ram=%.2f MiB",
                    phase ? phase : "runtime",
                    s.dmr_active ? "enabled" : "fallback",
                    peak_ram_mib, free_ram_mib);
    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_VMEM, "vmem_budget_telemetry",
                    "phase=%s peak_vmem=%.2f/112.00 MiB free_cdram=%.2f MiB",
                    phase ? phase : "runtime",
                    peak_vmem_mib, free_vmem_mib);
}
