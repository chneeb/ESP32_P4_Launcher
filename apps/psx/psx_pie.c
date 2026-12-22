/*
 * PlayStation app: which build of the UNAI GPU and of the PIE kernels runs.
 *
 * build.py builds gpulib_if.cpp (UNAI) three times, each prelinked into one object whose
 * symbols are all local except its renderer_* entry points, renamed with a suffix:
 *   _c   UNAI's C spans, plain RV32IMAFC (any chip; SAVE_DIR/nogpupie)
 *   _v1  + pcsx-esp32's polygon spans (unai_poly.c, unai_poly_*.S) with PIE in the v1.x
 *        encoding (-march .._xesppie), Zba/Zbb as RV32I (compat/zb_v1.inc)
 *   _v3  the same with Zba/Zbb/Zbs and PIE in the v3.x encoding (-march .._zba_zbb_zbs_zcb_xespv)
 * PIE's instructions are the same on both generations, the encodings are not: each copy
 * faults on the other's chips. gpulib (gpu.c, gpu_async.c) calls renderer_*; these forward
 * to the copy psx_gpu_pick() chose before the core starts, as e3d picks its SIMD set.
 *
 * The kernels on the emulator's thread come the same way (kern_c / _v1 / _v3): bgr555_to_rgb565
 * (frames, cspace_rgb565.c; _c = its C loop), spu_mix (dfsound channel mixing), vram_copy48_esp_pie
 * (48-byte VRAM lines) and mdec_rgb24 (MDEC RGB24 output; v1.x does its one esp.vsl.s32 with adds).
 * Each checks itself against C before it runs (cspace: first frame; spu_mix_check and
 * mdec_rgb24_check: psx_kern_check()); without a copy or a passed check the core's C code runs.
 */
#include <stdint.h>
#include <string.h>
#include "papp/papp.h"

struct rearmed_cbs;
struct psx_gpu_screen;

#define RENDERER_FNS(X, s) \
    X(int, renderer_do_cmd_list, (uint32_t *list, int count, uint32_t *ex_regs, int *cycles_sum, \
      int *cycles_last, int *last_cmd), (list, count, ex_regs, cycles_sum, cycles_last, last_cmd), s) \
    X(int, renderer_init, (void), (), s) \
    X(void, renderer_finish, (void), (), s) \
    X(void, renderer_sync_ecmds, (uint32_t *ecmds), (ecmds), s) \
    X(void, renderer_update_caches, (int x, int y, int w, int h, int state_changed), (x, y, w, h, state_changed), s) \
    X(void, renderer_flush_queues, (void), (), s) \
    X(void, renderer_set_interlace, (int enable, int is_odd), (enable, is_odd), s) \
    X(void, renderer_set_field, (int mode, int i480, int d, int reset), (mode, i480, d, reset), s) \
    X(int, renderer_get_field, (void), (), s) \
    X(int, renderer_ilace_rows, (void), (), s) \
    X(void, renderer_set_config, (const struct rearmed_cbs *config), (config), s) \
    X(void, renderer_notify_screen_change, (const struct psx_gpu_screen *screen), (screen), s)

#define DECL(ret, name, params, args, s) ret name##s params;
RENDERER_FNS(DECL, _c)
RENDERER_FNS(DECL, _v1)
RENDERER_FNS(DECL, _v3)

typedef struct {
#define FIELD(ret, name, params, args, s) ret (*name) params;
    RENDERER_FNS(FIELD, )
} renderer_t;

#define ENTRY(ret, name, params, args, s) name##s,
static const renderer_t r_c = { RENDERER_FNS(ENTRY, _c) };
static const renderer_t r_v1 = { RENDERER_FNS(ENTRY, _v1) };
static const renderer_t r_v3 = { RENDERER_FNS(ENTRY, _v3) };

static const renderer_t *r = &r_c;

#define FORWARD(ret, name, params, args, s) ret name params { return r->name args; }
RENDERER_FNS(FORWARD, )

const char *psx_gpu_pick(int chip_rev, int no_pie)
{
    if (no_pie || chip_rev < 0) {
        r = &r_c;
        return "C spans";
    }
    r = chip_rev >= 300 ? &r_v3 : &r_v1;
    return chip_rev >= 300 ? "PIE polygon spans, v3.x encoding" : "PIE polygon spans, v1.x encoding";
}

/* ---- the PIE kernels ---- */
#define KERN_FNS(X, s) \
    X(void, bgr555_to_rgb565, (void *dst, const void *src, int pixels), (dst, src, pixels), s) \
    X(int, spu_mix, (int *sum, const int *src, int count, int lv, int rv), (sum, src, count, lv, rv), s) \
    X(int, spu_mix_check, (void), (), s) \
    X(void, vram_copy48_esp_pie, (void *dst, const void *src), (dst, src), s) \
    X(int, mdec_rgb24, (const int *blk, unsigned char *image), (blk, image), s) \
    X(int, mdec_rgb24_check, (void), (), s) \
    X(void, mdec_rgb24_counts, (uint32_t *fast, uint32_t *fallback), (fast, fallback), s)

void bgr555_to_rgb565_c(void *dst, const void *src, int pixels);
#define KDECL(ret, name, params, args, s) ret name##s params;
KERN_FNS(KDECL, _v1)
KERN_FNS(KDECL, _v3)

typedef struct {
#define KFIELD(ret, name, params, args, s) ret (*name) params;
    KERN_FNS(KFIELD, )
} kern_t;

static const kern_t k_c = { .bgr555_to_rgb565 = bgr555_to_rgb565_c };
#define KENTRY(ret, name, params, args, s) name##s,
static const kern_t k_v1 = { KERN_FNS(KENTRY, _v1) };
static const kern_t k_v3 = { KERN_FNS(KENTRY, _v3) };

static const kern_t *k = &k_c;

void bgr555_to_rgb565(void *dst, const void *src, int pixels) { k->bgr555_to_rgb565(dst, src, pixels); }
int spu_mix(int *sum, const int *src, int count, int lv, int rv)
{
    return k->spu_mix ? k->spu_mix(sum, src, count, lv, rv) : 0;
}
int spu_mix_check(void) { return k->spu_mix_check ? k->spu_mix_check() : 0; }
void vram_copy48_esp_pie(void *dst, const void *src)
{
    if (k->vram_copy48_esp_pie)
        k->vram_copy48_esp_pie(dst, src);
    else
        memcpy(dst, src, 48);
}
int mdec_rgb24(const int *blk, unsigned char *image) { return k->mdec_rgb24 ? k->mdec_rgb24(blk, image) : 0; }
int mdec_rgb24_check(void) { return k->mdec_rgb24_check ? k->mdec_rgb24_check() : 0; }
void mdec_rgb24_counts(uint32_t *fast, uint32_t *fallback)
{
    if (k->mdec_rgb24_counts)
        k->mdec_rgb24_counts(fast, fallback);
    else
        *fast = *fallback = 0;
}

/* The kernels for this chip (no_pie: the C code). Before the core starts. */
const char *psx_kern_pick(int chip_rev, int no_pie)
{
    if (no_pie || chip_rev < 0) {
        k = &k_c;
        return "C";
    }
    k = chip_rev >= 300 ? &k_v3 : &k_v1;
    return chip_rev >= 300 ? "PIE, v3.x encoding (frames, SPU, VRAM lines, MDEC)"
                           : "PIE, v1.x encoding (frames, SPU, VRAM lines, MDEC)";
}

/* The checks that run before use, on the emulator's thread (the one that mixes and decodes) */
void psx_kern_check(void)
{
    spu_mix_check();
    mdec_rgb24_check();
}
