/*
 * PlayStation app: what the PCSX core and the RV32 recompiler ask of the platform
 * (replaces pcsx-esp32's rv32rec_esp.c and main/pcsx_map.c).
 *   code memory   MEM v2 executable PSRAM (papp_code_alloc / papp_code_sync); none = interpreter
 *   core memory   PS1 RAM, VRAM, BIOS, scratchpad: PSRAM, 64 KB aligned (stable cache-set placement)
 * GPL-3.0-or-later (as the pcsx-esp32 port code it replaces).
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "papp/papp.h"
#include "rv32rec.h"
#include "../libpcsxcore/psxmem_map.h"

#ifndef MAP_FAILED
#define MAP_FAILED ((void *)-1)
#endif

bool psx_nojit;                                   /* psx_run.c: the interpreter only */
unsigned psx_code_bytes;
void *psx_code_ptr;                               /* psx_prof.c: the code cache's range */

void *rv32rec_exec_alloc(size_t size)
{
    void *code = psx_nojit ? NULL : papp_code_alloc(size);
    if (code) psx_code_bytes = (unsigned)size, psx_code_ptr = code;
    papp_log("PSX: JIT code cache %u KB %s; PSRAM free %u KB\n", (unsigned)(size / 1024),
             code ? "allocated" : "not allocated", (unsigned)(papp_mem_free_size(PAPP_MEM_LARGE) / 1024));
    return code;
}

void rv32rec_exec_free(void *code)
{
    papp_code_free(code);
    psx_code_bytes = 0;
}

int rv32rec_exec_publish(void *code, size_t size)
{
    return papp_code_sync(code, size) == PAPP_E_OK;
}

int64_t rv32rec_now_us(void) { return papp_time_us(); }

static void *map(unsigned long addr, size_t size, enum psxMapTag tag, int *can_retry_addr)
{
    (void)addr;
    *can_retry_addr = 0;
    void *p = papp_alloc(size, PAPP_MEM_LARGE, 64 * 1024);
    if (p) memset(p, 0, size);
    papp_log("PSX: map %u KB tag %d at %p\n", (unsigned)(size / 1024), (int)tag, p);
    return p ? p : MAP_FAILED;
}

static void unmap(void *ptr, size_t size, enum psxMapTag tag)
{
    (void)size;
    (void)tag;
    papp_free(ptr);
}

/* psxRegs and the GTE words after it (compat/psx_regs.h): a block on psx_run()'s stack */
void *psx_regs_ptr, *psx_gte_known_ptr, *psx_gte_unr_ptr;

void psx_regs_place(void *regs)
{
    psx_regs_ptr = regs;
    psx_gte_known_ptr = (uint8_t *)regs + RV32REC_KNOWN_BOARD;
    psx_gte_unr_ptr = (uint8_t *)regs + RV32REC_KNOWN_BOARD + 4;
}

void psx_map_init(void)
{
    psxMapHook = map;
    psxUnmapHook = unmap;
}

/* unai_poly.c's GTE_PIE_USED(): a PIE GPU kernel ran. The JIT keeps the GTE rotation rows in
   PIE q4-q6 while RV32REC_GTE_Q is set in rv32rec_gte_known; PIE registers belong to each
   thread, so only a kernel on the emulator's thread (main thread, core 0: GPU thread off)
   changes them. */
void psx_gpu_pie_used(void)
{
    int core;
    __asm__ volatile("csrr %0, mhartid" : "=r"(core));
    if (core == 0 && !papp_thread_self())
        *(uint32_t *)psx_gte_known_ptr &= ~RV32REC_GTE_Q;
}
