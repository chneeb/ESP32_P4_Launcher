/* Sampling profiler for v1 games (v1build perf=True + QPROF=1 in the environment; the game calls
 * qprof_start / qprof_stop): a 5 kHz hardware timer on core 0 (the game's core) reads
 * the interrupted PC (mepc) and counts it in a histogram of 64-byte buckets over the app's code. Runs during a
 * timedemo; the histogram goes to /sd/review/qprof.bin: u32 base (runtime address of _papp_start), u32 bucket
 * shift, u32 nbuckets, u32 other (samples outside the app's code), u32 counts[nbuckets]; resolve it with the
 * ELF (_papp_start's ELF address = base). qprof_out.bin = every 8th PC outside the app's code (launcher ELF),
 * qprof_muldf3.bin = the same histogram of __muldf3's callers, qprof_fast.bin = the histogram of the app's FAST
 * code (counted in "other" too; base field = the ELF address 0x10000000). QPROF_DIRECT builds start the timer from the
 * game thread (PSRAM stack): fails on launchers <= 0.50.0. */
#ifdef QPROF
#include "papp/papp.h"
#include <stdio.h>
#include <stdint.h>

#define QP_SHIFT   7                        /* 128-byte buckets: 1 MB of code (Duke 3D is 760 KB) */
#define QP_BUCKETS 8192

PAPP_FAST_BSS static uint32_t qp_counts[QP_BUCKETS];
PAPP_FAST_BSS static uint32_t qp_other, qp_base, qp_on, qp_calls;
PAPP_FAST_BSS static uint32_t qp_out[4096], qp_nout;     /* every 8th PC outside the app code */
#define QP_FAST_BUCKETS 2048                                 /* the app's FAST code (SRAM), 128 KB */
PAPP_FAST_BSS static uint32_t qp_fast[QP_FAST_BUCKETS], qp_fast_base;
extern char __fast_start[];
static papp_irq_t *qp_timer;

PAPP_FAST void qprof_anchor(void) {}

PAPP_FAST static void qp_isr(void *arg, const papp_irq_ctx_t *ctx)
{
    (void)arg; (void)ctx;
    qp_calls++;
    if (!qp_on) return;
    uint32_t pc;
    __asm__ volatile("csrr %0, mepc" : "=r"(pc));
    uint32_t off = pc - qp_base;
    if (off < (QP_BUCKETS << QP_SHIFT)) qp_counts[off >> QP_SHIFT]++;
    else if (pc - qp_fast_base < (QP_FAST_BUCKETS << QP_SHIFT)) { qp_fast[(pc - qp_fast_base) >> QP_SHIFT]++; qp_other++; }
    else if ((qp_other++ & 7) == 0 && qp_nout < 4096) qp_out[qp_nout++] = pc;
}

static int qp_start_fn(void *arg) { (void)arg; return papp_irq()->timer_start(qp_timer, 200, true); }

void qprof_start(void)
{
    const papp_if_irq_t *irq = papp_irq();
    if (!irq) { papp_log("qprof: no IRQ interface\n"); return; }
    /* the lowest address of the app's code: .text starts with _papp_start; FAST code is elsewhere (SRAM) */
    extern void _papp_start(void);
    qp_base = (uint32_t)(uintptr_t)_papp_start;
    for (int i = 0; i < QP_BUCKETS; i++) qp_counts[i] = 0;
    qp_other = 0;
    qp_nout = 0;
    qp_fast_base = (uint32_t)(uintptr_t)__fast_start;
    for (int i = 0; i < QP_FAST_BUCKETS; i++) qp_fast[i] = 0;
    if (!qp_timer) {
        papp_irq_cfg_t c = { .core = 0, .priority = 1, .isr = qp_isr };
        if (irq->timer_attach(&c, &qp_timer) != PAPP_E_OK) { papp_log("qprof: no timer\n"); return; }
    }
    qp_on = 1;
    /* launcher <= 0.50 passes timer_start's alarm settings on the caller's stack, which IDF refuses from a
     * PSRAM stack (the game thread's): start it from a thread with an internal stack */
#ifdef QPROF_DIRECT
    int r = qp_start_fn(NULL);
#else
    papp_thread_cfg_t tc = { .name = "qprof", .stack_size = 4096, .prio = PAPP_PRIO_NORMAL, .core = 0 };
    papp_thread_t *th = papp_thread_create(qp_start_fn, NULL, &tc);
    int r = -99;
    if (th) papp_thread_join(th, PAPP_WAIT_FOREVER, &r);
#endif
    papp_log("qprof: on, base %08x, start %d\n", (unsigned)qp_base, r);
}

/* Calls of the soft-double multiply by caller (link with -Wl,--wrap=__muldf3): which code still uses double */
static uint32_t qp_callers[QP_BUCKETS];
static uint32_t qp_callers_other;
extern double __real___muldf3(double a, double b);
double __wrap___muldf3(double a, double b)
{
    if (qp_on) {
        uint32_t off = (uint32_t)(uintptr_t)__builtin_return_address(0) - qp_base;
        if (off < (QP_BUCKETS << QP_SHIFT)) qp_callers[off >> QP_SHIFT]++;
        else qp_callers_other++;
    }
    return __real___muldf3(a, b);
}

static void qp_save(const char *path, const uint32_t *counts, uint32_t other)
{
    FILE *f = fopen(path, "wb");
    if (!f) { papp_log("qprof: can't write %s\n", path); return; }
    uint32_t hdr[4] = { qp_base, QP_SHIFT, QP_BUCKETS, other };
    fwrite(hdr, sizeof hdr, 1, f);
    fwrite(counts, sizeof(uint32_t) * QP_BUCKETS, 1, f);
    fclose(f);
}

void qprof_stop(void)
{
    if (!qp_timer) return;
    qp_on = 0;
    papp_irq()->timer_stop(qp_timer);
    uint32_t total = qp_other;
    for (int i = 0; i < QP_BUCKETS; i++) total += qp_counts[i];
    qp_save("/sd/review/qprof.bin", qp_counts, qp_other);
    qp_save("/sd/review/qprof_muldf3.bin", qp_callers, qp_callers_other);
    {   /* FAST code: same layout, base = the ELF's __fast_start (0x10000000) */
        FILE *ff = fopen("/sd/review/qprof_fast.bin", "wb");
        if (ff) {
            uint32_t hdr[4] = { 0x10000000u, QP_SHIFT, QP_FAST_BUCKETS, 0 };
            fwrite(hdr, sizeof hdr, 1, ff);
            fwrite(qp_fast, sizeof qp_fast, 1, ff);
            fclose(ff);
        }
    }
    FILE *f = fopen("/sd/review/qprof_out.bin", "wb");
    if (f) { fwrite(qp_out, 4, qp_nout, f); fclose(f); }
    papp_log("qprof: %u calls, %u samples, %u outside the app's PSRAM code\n", (unsigned)qp_calls, (unsigned)total,
             (unsigned)qp_other);
}
#endif
