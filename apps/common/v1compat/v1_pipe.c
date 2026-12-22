/* v1 games' frames out on core 1 (v1build perf=True: Quake, Duke 3D): the game (core 0) hands over the
 * finished 8-bit frame and its palette;
 * a worker converts it to RGB565 and presents it while the game draws the next frames. The worker converts
 * straight into a 2-buffer surface's back buffer and presents asynchronously (Duke 3D: 55 -> 60 fps on the
 * 7" v3, 51 -> 59 on the v1), or with V1_PIPE_SYNC into its own buffer + a synchronous present (Quake,
 * which isn't held up by the present: the async way was 0.5-0.8 fps slower there). Up to QVP_DEPTH
 * frames wait for the worker (the game then draws into a third buffer), so a slow present (the panel's
 * flip) doesn't stop the game; VID_Update waits only when both are still queued. */
#include "papp/papp.h"
#include <stdint.h>
#include <string.h>

void v1_present_owner(void);
uint16_t *v1_frame_lock(int w, int h, int *stride);
void v1_frame_present(void);

typedef void (*qvp_present_fn)(const uint16_t *rgb, int w, int h);

#define QVP_DEPTH 1          /* 2 measured the same in the timedemo (7" v1 and v3) */

static papp_sem_t *s_go, *s_free;
static papp_thread_t *s_worker;
static struct { const uint8_t *src; uint16_t lut[256]; } s_q[QVP_DEPTH];
static int s_head, s_tail;
static uint16_t *s_dst;
static int s_w, s_h;
static qvp_present_fn s_present;

/* 4 pixels per step: one 32-bit read of indices, two 32-bit writes */
static void convert(const uint8_t *src, uint16_t *dst, int n, const uint16_t *lut)
{
    const uint32_t *s = (const uint32_t *)src;
    uint32_t *d = (uint32_t *)dst;
    for (int i = 0; i < n / 4; i++) {
        uint32_t p = s[i];
        d[2 * i]     = lut[p & 0xFF] | (uint32_t)lut[(p >> 8) & 0xFF] << 16;
        d[2 * i + 1] = lut[(p >> 16) & 0xFF] | (uint32_t)lut[p >> 24] << 16;
    }
}

static int worker(void *arg)
{
    (void)arg;
    for (;;) {
        papp_sem_take(s_go, PAPP_WAIT_FOREVER);
#ifndef V1_PIPE_SYNC
        int stride;
        uint16_t *fb = v1_frame_lock(s_w, s_h, &stride);    /* the back buffer (waits until it's free) */
        if (fb) {
            for (int y = 0; y < s_h; y++)
                convert(s_q[s_tail].src + y * s_w, fb + y * stride, s_w, s_q[s_tail].lut);
            s_tail = (s_tail + 1) % QVP_DEPTH;
            v1_frame_present();                               /* queued: scaled + flipped by the launcher */
            papp_sem_give(s_free);                            /* after it: v1_present_idle = nothing in flight */
            continue;
        }
#endif
        convert(s_q[s_tail].src, s_dst, s_w * s_h, s_q[s_tail].lut);
        s_tail = (s_tail + 1) % QVP_DEPTH;
        s_present(s_dst, s_w, s_h);           /* synchronous (1-buffer surface): s_dst is free after it */
        papp_sem_give(s_free);
    }
    return 0;
}

/* false: no thread (the caller converts and presents itself). The caller rotates QVP_DEPTH + 1 frame buffers. */
int qvp_depth(void) { return QVP_DEPTH; }

bool qvp_start(uint16_t *rgb, int w, int h, qvp_present_fn present)
{
    s_go = papp_sem_create(0, QVP_DEPTH);
    s_free = papp_sem_create(QVP_DEPTH, QVP_DEPTH);
    s_dst = rgb; s_w = w; s_h = h; s_present = present;
    papp_thread_cfg_t c = { .name = "v1_vid", .stack_size = 4096, .prio = PAPP_PRIO_NORMAL, .core = 1 };
    if (s_go && s_free) s_worker = papp_thread_create(worker, NULL, &c);
    if (!s_worker) return false;
    v1_present_owner();                  /* this (game) thread keeps the screen-edge taps */
    return true;
}

/* Hand over a finished frame. When this returns at most QVP_DEPTH frames are queued (this one included),
 * so the buffer of the frame QVP_DEPTH submits back is free to draw into. */
void qvp_submit(const uint8_t *frame, const uint16_t *lut)
{
    papp_sem_take(s_free, PAPP_WAIT_FOREVER);    /* a queue slot */
    s_q[s_head].src = frame;
    memcpy(s_q[s_head].lut, lut, sizeof s_q[s_head].lut);
    s_head = (s_head + 1) % QVP_DEPTH;
    papp_sem_give(s_go);
}

/* The v1 host calls this before its volume box: no present of ours may land on top of it */
void v1_present_idle(void)
{
    if (!s_worker) return;
    for (int i = 0; i < QVP_DEPTH; i++) papp_sem_take(s_free, PAPP_WAIT_FOREVER);   /* the queue is empty */
    for (int i = 0; i < QVP_DEPTH; i++) papp_sem_give(s_free);
}

/* Internal SRAM for a hot buffer (the z-buffer), only while keep bytes of DMA-capable internal RAM stay
 * free for the launcher (SD card, Wi-Fi). NULL: use PSRAM. */
void *qmem_fast(size_t size, size_t keep)
{
    size_t before = papp_mem_free_size(PAPP_MEM_FAST | PAPP_MEM_DMA);
    if (before < size + keep) {
        papp_log("v1: %u bytes stay in PSRAM (internal DMA RAM free %u)\n", (unsigned)size, (unsigned)before);
        return NULL;
    }
    void *p = papp_alloc(size, PAPP_MEM_FAST, 16);
    size_t after = papp_mem_free_size(PAPP_MEM_FAST | PAPP_MEM_DMA);
    if (p && after < keep) { papp_free(p); p = NULL; }
    papp_log("v1: %u bytes in %s (internal DMA RAM free %u -> %u)\n", (unsigned)size, p ? "internal SRAM" : "PSRAM",
             (unsigned)before, (unsigned)(p ? after : before));
    return p;
}

/* The L2 cache's autoload over all of PSRAM (launcher 0.50+, MEM v4; earlier ones refuse it): +1 fps on the
 * 7" v1 and v3 in the timedemo. Q_AUTOLOAD=2 builds: only over the surface cache (+0.3), 0: off. */
#ifndef Q_AUTOLOAD
#define Q_AUTOLOAD 1
#endif
void qmem_autoload(const void *surfcache, size_t size)
{
#if Q_AUTOLOAD == 1
    int r = papp_mem_cache_autoload(0, NULL, 1);
    papp_log("v1: L2 autoload over all of PSRAM: %d\n", r);
#elif Q_AUTOLOAD == 2
    int r = papp_mem_cache_autoload(0, surfcache, size);
    papp_log("v1: L2 autoload over the surface cache: %d\n", r);
#else
    (void)surfcache; (void)size;
#endif
}
