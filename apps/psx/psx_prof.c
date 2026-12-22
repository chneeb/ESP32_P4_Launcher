/*
 * PlayStation app: sampling profiler (debug aid, on with SAVE_DIR/prof).
 *
 * A hardware timer per core interrupts every PROF_US and its direct handler (PAPP_FAST, internal SRAM)
 * stores mepc, the PC the core was running, in a ring. A thread on core 1 folds the rings into a PC
 * histogram in PSRAM. psx_prof_mark() (each 5 s stats line) has the thread write the histogram since the
 * last mark to /sd/review/prof/w<n>.txt (n from 0 each run: clear the folder first) and start a new one:
 *   anchor <runtime address of psx_prof_mark>    (the ELF symbol gives the app's load offset)
 *   jit <base> <size>                            (the recompiler's code cache)
 *   samples <core 0> <core 1> lost <n> full <n>
 *   <pc> <core> <count>                          (by count)
 * apps/psx/prof_report.py turns that into functions with the app's ELF (and the launcher's, if it is the
 * board's exact build). An interrupt held off by a critical section is taken where interrupts come back on:
 * such time shows as the launcher's vPortExitCriticalMultiCore.
 *
 * Copyright (C) 2026 the ESP32-P4 Launcher authors. SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <papp/papp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define PROF_US   500                    /* 2 kHz per core */
#define RING      256                    /* per core, a power of two; drained every 20 ms (40 samples) */
#define TABLE     32768                  /* histogram slots, a power of two */

static PAPP_FAST_BSS uint32_t s_ring[2][RING];
static PAPP_FAST_BSS volatile uint32_t s_head[2];

static inline __attribute__((always_inline)) void sample(int core)
{
    uint32_t pc;
    __asm__ volatile("csrr %0, mepc" : "=r"(pc));
    uint32_t h = s_head[core];
    s_ring[core][h & (RING - 1)] = pc;
    s_head[core] = h + 1;
}

static PAPP_FAST void prof_isr0(void *arg, const papp_irq_ctx_t *ctx) { (void)arg; (void)ctx; sample(0); }
static PAPP_FAST void prof_isr1(void *arg, const papp_irq_ctx_t *ctx) { (void)arg; (void)ctx; sample(1); }

typedef struct { uint32_t key, n; } slot_t;    /* key = pc | core (PCs are even) */

static slot_t *s_tab;
static uint32_t s_used, s_full, s_lost, s_count[2];
static volatile int s_mark;
static int s_window;
static uintptr_t s_jit_base;
static uint32_t s_jit_size;
static papp_thread_t *s_thread;

void psx_prof_mark(void);

static void add(uint32_t key)
{
    uint32_t i = (key * 2654435761u) >> 17;      /* 15 bits */
    for (int probe = 0; probe < 64; probe++, i = (i + 1) & (TABLE - 1)) {
        if (s_tab[i].key == key) { s_tab[i].n++; return; }
        if (!s_tab[i].n) {
            if (s_used >= TABLE * 3 / 4) break;
            s_tab[i].key = key; s_tab[i].n = 1; s_used++;
            return;
        }
    }
    s_full++;
}

static int by_count(const void *a, const void *b)
{
    const slot_t *x = a, *y = b;
    return x->n < y->n ? 1 : x->n > y->n ? -1 : 0;
}

static void dump(void)
{
    char path[48];
    snprintf(path, sizeof(path), "/sd/review/prof/w%02d.txt", s_window++);
    slot_t *v = malloc(s_used * sizeof(slot_t) + 1);
    uint32_t n = 0;
    if (v)
        for (uint32_t i = 0; i < TABLE; i++)
            if (s_tab[i].n) v[n++] = s_tab[i];
    FILE *f = fopen(path, "w");
    if (f && v) {
        qsort(v, n, sizeof(*v), by_count);
        fprintf(f, "anchor %08lx\njit %08lx %lu\nsamples %lu %lu lost %lu full %lu\n",
                (unsigned long)(uintptr_t)psx_prof_mark, (unsigned long)s_jit_base, (unsigned long)s_jit_size,
                (unsigned long)s_count[0], (unsigned long)s_count[1], (unsigned long)s_lost, (unsigned long)s_full);
        for (uint32_t i = 0; i < n; i++)
            fprintf(f, "%08lx %lu %lu\n", (unsigned long)(v[i].key & ~1u), (unsigned long)(v[i].key & 1),
                    (unsigned long)v[i].n);
    }
    if (f) fclose(f);
    free(v);
    memset(s_tab, 0, TABLE * sizeof(slot_t));
    s_used = s_full = s_lost = s_count[0] = s_count[1] = 0;
}

static int prof_thread(void *arg)
{
    uint32_t tail[2] = { s_head[0], s_head[1] };
    (void)arg;
    while (!papp_exit_requested()) {
        papp_delay_ms(20);
        for (int c = 0; c < 2; c++) {
            uint32_t head = s_head[c];
            if (head - tail[c] > RING) { s_lost += head - tail[c] - RING; tail[c] = head - RING; }
            for (; tail[c] != head; tail[c]++) {
                add(s_ring[c][tail[c] & (RING - 1)] | (uint32_t)c);
                s_count[c]++;
            }
        }
        if (s_mark) { s_mark = 0; dump(); }
    }
    return 0;
}

/* Starts sampling both cores; jit = the recompiler's code cache (may be NULL). */
void psx_prof_start(void *jit, uint32_t jit_size)
{
    const papp_if_irq_t *irq = papp_irq();
    s_jit_base = (uintptr_t)jit;
    s_jit_size = jit_size;
    if (!irq) { papp_log("PSX: prof: no IRQ service\n"); return; }
    s_tab = papp_alloc(TABLE * sizeof(slot_t), PAPP_MEM_LARGE, 16);
    if (!s_tab) { papp_log("PSX: prof: no memory\n"); return; }
    memset(s_tab, 0, TABLE * sizeof(slot_t));
    mkdir("/sd/review/prof", 0777);
    papp_thread_cfg_t cfg = { .name = "psx_prof", .stack_size = 6144, .prio = PAPP_PRIO_LOW, .core = 1 };
    s_thread = papp_thread_create(prof_thread, NULL, &cfg);
    for (int c = 0; c < 2; c++) {
        papp_irq_cfg_t ic = { .core = (int8_t)c, .priority = 1, .isr = c ? prof_isr1 : prof_isr0 };
        papp_irq_t *t;
        int r = irq->timer_attach(&ic, &t);
        if (r == PAPP_E_OK) r = irq->timer_start(t, PROF_US, true);
        papp_log("PSX: prof: core %d timer %s\n", c, r == PAPP_E_OK ? "on" : "failed");
    }
}

/* The histogram since the previous mark goes to the next file. */
void psx_prof_mark(void)
{
    if (s_thread) s_mark = 1;
}
