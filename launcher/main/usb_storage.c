/* One-shot isolated boot. No App Manager, DevLink, C6 networking, Store,
 * file manager, USB host, or home tasks can touch /sd while USB owns it. */
#include "usb_storage.h"
#include "usb_storage_guard.h"
#include "bsp.h"
#include "lx_comp.h"
#include "lx_gfx.h"
#include "lx_usbd.h"
#include "esp_attr.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

#define STORAGE_MAGIC 0x53444D53u
static RTC_NOINIT_ATTR uint32_t s_request;

/* Boards whose DevLink USB-C port (USB-Serial-JTAG on PHY 0, as for HIDD) was tried as a USB drive.
 * Others (Elecrow: DevLink on a UART bridge; Waveshare 3.5" / 7B: not tried) stay out until tried. */
bool usb_storage_supported(void)
{
    static const char *const ok[] = { "guition_p4_43", "guition_p4_43_v3", "guition_p4_7", "guition_p4_7_v3",
                                      "m5stack_tab5" };
    const char *id = bsp_info()->id;
    for (size_t i = 0; i < sizeof(ok) / sizeof(ok[0]); i++)
        if (!strcmp(id, ok[i])) return true;
    return false;
}

bool usb_storage_requested(void)
{
    bool requested = s_request == STORAGE_MAGIC && esp_reset_reason() == ESP_RST_SW;
    s_request = 0; /* one shot, including failure/panic */
    return requested && usb_storage_supported();
}

void usb_storage_request_restart(void)
{
    s_request = STORAGE_MAGIC;
    esp_restart();
}

static void center(lx_canvas_t *c, int y, const char *text, uint16_t color, int scale)
{
    while (scale > 1 && lx_text_width(text, scale) > c->w - 24) --scale;
    lx_text(c, (c->w - lx_text_width(text, scale)) / 2, y, text, color, scale);
}

typedef enum { STORAGE_STARTING, STORAGE_WAITING, STORAGE_IDLE, STORAGE_WRITING,
               STORAGE_EJECTED, STORAGE_ERROR, STORAGE_START_FAILED, STORAGE_RETURNING } storage_state_t;

static void draw(storage_state_t state, usb_storage_hold_t hold)
{
    const bsp_info_t *b = bsp_info();
    uint16_t *fb = lx_comp_launcher_begin();
    if (!fb) return;
    lx_canvas_t c;
    lx_canvas_init(&c, fb, b->display_w, b->display_h, b->display_rot);
    lx_fill(&c, 0, 0, c.w, c.h, LX_RGB(16, 25, 43));
    center(&c, c.h / 10, "USB SD STORAGE", LX_RGB(224, 240, 255), 3);
    const bool starting = state == STORAGE_STARTING;
    const bool ejected = state == STORAGE_EJECTED;
    const bool start_failed = state == STORAGE_START_FAILED;
    const bool returning = state == STORAGE_RETURNING || ejected || start_failed;
    const bool error = state == STORAGE_ERROR;
    const bool writing = state == STORAGE_WRITING;
    const bool waiting = state == STORAGE_WAITING;
    center(&c, c.h * 27 / 100, starting ? "Preparing card..." :
           ejected ? "PC ejected the card" : start_failed ? "Unable to start USB storage" : state == STORAGE_RETURNING ? "Returning to Launcher..." :
           error ? "Card I/O error" : waiting ? "Waiting for PC" : "Connected to PC",
           LX_RGB(105, 181, 255), 2);

    if (!starting && !start_failed) {
        const char *activity = ejected ? "Ejected" : error ? "Check card" :
            writing ? "Writing" : state == STORAGE_RETURNING ? "Returning" : "Idle";
        uint16_t color = ejected ? LX_RGB(102, 220, 159) :
            (writing || error) ? LX_RGB(255, 91, 91) : LX_RGB(255, 185, 71);
        int x = (c.w - lx_text_width(activity, 2) - 24) / 2;
        int y = c.h * 39 / 100;
        /* Small filled circular status light, and a text label (not color alone). */
        for (int dy = -6; dy <= 6; ++dy)
            for (int dx = -6; dx <= 6; ++dx)
                if (dx * dx + dy * dy <= 36) lx_fill(&c, x + 7 + dx, y + 7 + dy, 1, 1, color);
        lx_text(&c, x + 24, y, activity, color, 2);
    }
    if (starting || returning) {
        center(&c, c.h * 54 / 100, starting ? "Starting isolated USB mode" :
               "Returning to Launcher...", LX_RGB(220, 230, 243), 2);
    } else {
        center(&c, c.h * 54 / 100, waiting ? "Connect the DevLink USB port." :
               "Eject on PC for safe automatic return.", LX_RGB(220, 230, 243), 2);
        center(&c, c.h * 64 / 100, "Do not remove the SD card.", LX_RGB(255, 91, 91), 1);
        int x = 100, y = c.h - 115, width = c.w - 200;
        lx_fill(&c, x, y, width, 80, hold.busy ? LX_RGB(44, 52, 65) : LX_RGB(38, 84, 150));
        if (hold.progress)
            lx_fill(&c, x, y, width * hold.progress / 1000, 80, LX_RGB(30, 115, 82));
        center(&c, y + 15, hold.busy ? "Writing - please wait" :
               hold.require_release ? "Release to retry" : "Return to Launcher", LX_RGB(255, 255, 255), 2);
        center(&c, y + 51, hold.busy ? "" : hold.require_release ? "" : "Hold for 2 seconds",
               LX_RGB(215, 230, 250), 1);
    }
    lx_comp_launcher_end();
}

void usb_storage_run(void)
{
    /* Display and touch may be used, but no normal startup services. */
    if (bsp_display_init() != ESP_OK || lx_comp_init() != ESP_OK || bsp_touch_init() != ESP_OK)
        esp_restart();
    draw(STORAGE_STARTING, (usb_storage_hold_t){0});
    sdmmc_card_t *card = NULL;
    esp_err_t err = bsp_sdcard_mount("/sd");
    if (err == ESP_OK) err = lx_fat_sdcard_detach_for_usb("/sd", &card);
    if (err == ESP_OK) err = lx_usbd_msc_start(card);
    if (err != ESP_OK) {
        draw(STORAGE_START_FAILED, (usb_storage_hold_t){0});
        vTaskDelay(pdMS_TO_TICKS(3500));
        esp_restart();
    }
    usb_storage_guard_t guard = {0};
    int64_t next_draw = 0, ejected_at = 0;
    storage_state_t last_state = STORAGE_STARTING;
    usb_storage_hold_t last_hold = {0};
    for (;;) {
        lx_usbd_msc_poll();
        bool connected = lx_usbd_msc_connected();
        bool ejected = lx_usbd_msc_ejected();
        uint32_t generation;
        bool failed;
        bool pending = lx_usbd_msc_activity(&generation, &failed);
        int64_t now = esp_timer_get_time();
        /* Only a host START STOP UNIT eject is a verified safe return. */
        if (ejected && !ejected_at) ejected_at = now;
        if (ejected_at && now - ejected_at >= 3000000) break;

        bsp_touch_point_t pt;
        int w, h;
        lx_comp_display_size(&w, &h);
        bool held = !ejected_at && bsp_touch_read(&pt, 1) > 0 &&
                    pt.x >= 100 && pt.x < w - 100 && pt.y >= h - 115 && pt.y < h - 35;
        usb_storage_hold_t hold = usb_storage_guard_update(&guard, now, connected, pending, generation, held);
        storage_state_t state = ejected_at ? STORAGE_EJECTED :
            hold.busy ? STORAGE_WRITING : failed ? STORAGE_ERROR : connected ? STORAGE_IDLE : STORAGE_WAITING;

        /* Never restart if an observed WRITE10 command is still pending.
         * During the hold we continue polling USB; any write or link change
         * cancels it. Host-side cached writes are not visible to the device. */
        if (hold.progress == 1000) {
            draw(STORAGE_RETURNING, hold);
            break;
        }
        bool immediate = state != last_state || hold.require_release != last_hold.require_release ||
            (hold.progress == 0 && last_hold.progress > 0) || (hold.progress > 0 && last_hold.progress == 0);
        if (immediate || (hold.progress != last_hold.progress && now >= next_draw)) {
            draw(state, hold);
            last_state = state;
            last_hold = hold;
            next_draw = now + 50000; /* progress redraws at most 20 Hz */
        }
        vTaskDelay(1);
    }
    /* No command callbacks can race this: the polling loop has stopped and
     * all SD writes complete synchronously. A fresh boot mounts FAT anew. */
    lx_usbd_msc_stop();
    esp_restart();
}
