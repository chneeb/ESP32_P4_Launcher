/*
 * The Store: a launcher screen (the first tile on the home screen) that finds,
 * installs, updates and removes apps. Runs on the home task.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

void store_build(void);                 /* once, after the home screen */
void store_open(const char *id);        /* the front page, or (id) that app's page */
void store_tick(void);                  /* from the home task loop */
bool store_back(void);                  /* B / Esc: true when a Store screen took it */
bool store_focus(void);                 /* on a Store screen: its focus list is set again */
bool store_installing(void);            /* an app is being written to the card */
bool store_take_changed(void);          /* apps were installed or removed since the last call */
bool store_key(int code, int text);     /* a USB keyboard key on the Store's front page: true = taken (search) */
lv_obj_t *store_keyboard(void);         /* the search's on-screen keyboard while it is up, else NULL */
/* Removing an installed app from the home screen: its directory (under /sd/apps or a USB apps
 * root, one folder deep at most), and the removal itself: 1 = done, 0 = files left, -1 = an
 * install is running or the app has no directory of its own */
bool store_app_dir(const char *papp, char *dir, int len);
int store_remove_app(const char *papp);
int store_updates(void);                /* installed apps with a newer version online */

/* The install queue, shared with the first-start setup. Ids are the catalogue's, apps
 * ("game.doom") or data packs ("data.doom1"); the catalogue must have been read. */
typedef enum { STORE_Q_NONE, STORE_Q_WAITING, STORE_Q_DOING, STORE_Q_DONE, STORE_Q_FAILED } store_q_t;
bool store_catalogue_ready(void);
bool store_queue_add(const char *id);   /* false: not in the catalogue */
store_q_t store_queue_state(const char *id, int *percent);  /* DONE / FAILED stay until it is added again */
bool store_queue_busy(void);
void store_queue_cancel(void);          /* the waiting ones are dropped (state NONE) */
void store_set_root(const char *volume);   /* "/sd", "/usb".. for new installs; NULL = SD, else USB */

/* The catalogue for setup's choice: one entry per app and data pack, by group */
enum { STORE_G_TOOLS, STORE_G_EMU, STORE_G_GAMES, STORE_G_DATA, STORE_G_EDU, STORE_G_PROD, STORE_G_COMMUNITY, STORE_G_N };
typedef struct {
    char id[32];
    char name[32];
    char app[32];               /* data pack: the app it is for */
    long bytes;                 /* on the card once installed (data packs: unpacked) */
    uint8_t group;              /* STORE_G_* */
    bool have;                  /* installed (any version) */
} store_entry_t;
enum { STORE_CAT_NONE, STORE_CAT_READING, STORE_CAT_READY, STORE_CAT_FAILED };
int store_catalogue_status(void);       /* STORE_CAT_* */
int store_fetch_percent(void);         /* the catalogue read's data files and icons, -1 = not reading */
void store_fetch_now(void);             /* read the catalogue again (network up, Store idle) */
int store_entries(store_entry_t *out, int max);
