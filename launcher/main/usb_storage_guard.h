#pragma once
#include <stdbool.h>
#include <stdint.h>

/* All times are monotonic microseconds. The grace period is only an activity
 * indicator/debounce, never a proof that the host flushed its own cache. */
#define USB_STORAGE_HOLD_US 2000000LL
#define USB_STORAGE_QUIET_US 750000LL

typedef struct {
    uint32_t generation;
    int64_t quiet_until;
    int64_t held_since;
    bool holding, require_release, connected;
} usb_storage_guard_t;

typedef struct {
    bool busy, require_release;
    int progress; /* 0..1000; 1000 means one uninterrupted hold */
} usb_storage_hold_t;

static inline usb_storage_hold_t usb_storage_guard_update(usb_storage_guard_t *g,
        int64_t now, bool connected, bool pending, uint32_t generation, bool held)
{
    if (generation != g->generation || pending) g->quiet_until = now + USB_STORAGE_QUIET_US;
    bool connection_changed = connected != g->connected;
    g->connected = connected;
    g->generation = generation;
    bool busy = pending || now < g->quiet_until;
    if (!held) {
        g->holding = g->require_release = false;
    } else if (busy || connection_changed) {
        g->holding = false;
        g->require_release = true;
    } else if (!g->require_release && !g->holding) {
        g->held_since = now;
        g->holding = true;
    }
    int progress = 0;
    if (g->holding && held && !busy && !g->require_release) {
        int64_t elapsed = now - g->held_since;
        progress = elapsed >= USB_STORAGE_HOLD_US ? 1000 :
                   (int)(elapsed * 1000 / USB_STORAGE_HOLD_US);
    }
    return (usb_storage_hold_t){busy, g->require_release, progress};
}
