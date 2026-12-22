/*
 * First-start setup (docs/SETUP_PLAN.md): a board with no apps on its SD card or USB drives is taken
 * through storage, time zone, network and clock. Runs on the home task, like the Store.
 */
#pragma once
#include <stdbool.h>

void setup_init(void);                  /* home_start, once: DevLink's "setup" command */
bool setup_active(void);                /* a setup screen is up (or its keyboard / clock screen) */
bool setup_wanted(void);                /* at boot: no apps, no config/setup.txt, not after a crash */
void setup_open(int step);              /* 0 = from the start */
void setup_tick(void);                  /* from the home task loop */
/* poll_keys gives each key to setup first: true when a setup screen took it */
bool setup_key(int dx, int dy, int ok, int back);
