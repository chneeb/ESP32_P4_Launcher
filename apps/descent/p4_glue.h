/* Shared declarations of the ESP32-P4 glue for ChocolateDescent. */
#pragma once

/* Game data folder; the same glue builds Descent 2 (BUILD_DESCENT2, apps/descent2) */
#ifdef BUILD_DESCENT2
#define P4_DATA_DIR "/sd/roms/descent2"
#define P4_GAME_NAME "Descent 2"
#else
#define P4_DATA_DIR "/sd/roms/descent"
#define P4_GAME_NAME "Descent"
#endif

#ifdef __cplusplus
extern "C" {
#endif

void p4_shutdown(void);          /* stop the sound thread, free the surface */
void p4_poll_input(void);        /* keyboard + gamepad -> Descent key events */
void p4_check_exit(void);        /* HOME / DevLink stop: leave right away    */
void p4_sound_shutdown(void);
unsigned p4_sound_underruns(void); /* audio stream underruns so far (0 without sound) */
void p4_video_shutdown(void);

int p4_clock(int *month, int *day, int *hour, int *minute); /* 1 = the board clock is set */

extern int p4_menu_depth;        /* > 0 while a newmenu is on screen          */

#ifdef __cplusplus
}
#endif
