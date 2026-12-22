#include "usb_storage_guard.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    usb_storage_guard_t g = {0};
    usb_storage_hold_t h;
    /* Normal manual hold: progress, cancellation on release, exact two seconds. */
    h = usb_storage_guard_update(&g,0,true,false,0,false); assert(!h.busy);
    h = usb_storage_guard_update(&g,100,true,false,0,true); assert(h.progress==0);
    h = usb_storage_guard_update(&g,1000100,true,false,0,true); assert(h.progress==500);
    h = usb_storage_guard_update(&g,1100000,true,false,0,false); assert(h.progress==0);
    h = usb_storage_guard_update(&g,1200000,true,false,0,true); assert(h.progress==0);
    h = usb_storage_guard_update(&g,3199999,true,false,0,true); assert(h.progress==999);
    h = usb_storage_guard_update(&g,3200000,true,false,0,true); assert(h.progress==1000);

    /* A complete fast WRITE10 between two polls must cancel a near-finished hold. */
    g = (usb_storage_guard_t){0};
    usb_storage_guard_update(&g,0,true,false,0,false);
    usb_storage_guard_update(&g,1,true,false,0,true);
    h = usb_storage_guard_update(&g,1999001,true,false,2,true);
    assert(h.busy && h.progress==0 && h.require_release);
    h = usb_storage_guard_update(&g,2749001,true,false,2,true);
    assert(!h.busy && h.progress==0 && h.require_release);
    h = usb_storage_guard_update(&g,3000000,true,false,2,true); assert(!h.progress);
    usb_storage_guard_update(&g,3000001,true,false,2,false);
    usb_storage_guard_update(&g,3000002,true,false,2,true);
    h = usb_storage_guard_update(&g,5000002,true,false,2,true); assert(h.progress==1000);

    /* Long gaps between chunks of one WRITE10 cannot be mistaken for idle. */
    h = usb_storage_guard_update(&g,6000000,true,true,3,true); assert(h.busy && !h.progress);
    h = usb_storage_guard_update(&g,20000000,true,true,3,false); assert(h.busy && !h.require_release);
    h = usb_storage_guard_update(&g,20000001,true,false,4,true); assert(h.busy && h.require_release);
    h = usb_storage_guard_update(&g,20750001,true,false,4,false); assert(!h.busy && !h.require_release);

    /* Unplug/reconnect cancels an ongoing hold; never completes it automatically. */
    usb_storage_guard_update(&g,21000000,true,false,4,true);
    h = usb_storage_guard_update(&g,22000000,false,false,4,true); assert(!h.progress && h.require_release);
    h = usb_storage_guard_update(&g,24000000,false,false,4,true); assert(!h.progress && h.require_release);
    usb_storage_guard_update(&g,24000001,false,false,4,false);
    usb_storage_guard_update(&g,24000002,false,false,4,true);
    h = usb_storage_guard_update(&g,26000002,false,false,4,true); assert(h.progress==1000);
    puts("USB storage guard: timing, cancellation, fast and pending writes, disconnect passed");
}
