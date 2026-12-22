/*
 * Descent 2 (ChocolateDescent 2) on the ESP32-P4 Launcher: entry point.
 * Game data: /sd/roms/descent2 = the Descent 2 Interactive Demo (d2demo.hog, .pig, .ham)
 * or the full game, PC version 1.2 (descent2.hog, .ham, groupa.pig, ...).
 * Pilots, saves, config and scores are written beside them.
 * The glue (video, input, sound, music, files) is apps/descent's, built with BUILD_DESCENT2.
 * MIT License (this file); the engine is under the Parallax source license (chocolate/copying.txt).
 */
#include <stdio.h>
#include <string.h>
#include "papp/papp.h"
#include "p4_glue.h"

/* C linkage: a C++ const global is internal and the packer would not find the manifest */
extern "C" const papp_manifest_t __papp_manifest;
PAPP_MANIFEST(.id = "game.descent2", .name = "Descent 2", .version = PAPP_APP_VERSION,
              .main_stack = 262144, .flags = PAPP_MF_STACK_PSRAM);

extern int D_DescentMain(int argc, const char **argv);

static bool have(const char *name)
{
    char path[96];
    snprintf(path, sizeof(path), "%s/%s", P4_DATA_DIR, name);
    return papp_fs() && papp_fs()->size(path) > 0;
}

int main(int argc, char **argv)
{
    bool demo = have("d2demo.hog") && have("d2demo.pig") && have("d2demo.ham");
    bool full = have("descent2.hog") && have("descent2.ham");
    if (!demo && !full) {
        papp_ui_message("Descent 2",
                        "Game data not found.\n\n"
                        "Copy D2DEMO.HOG, D2DEMO.PIG and D2DEMO.HAM\n"
                        "(Descent 2 Interactive Demo), or the files of\n"
                        "Descent 2 (PC version 1.2), to\n" P4_DATA_DIR "/");
        return 1;
    }
    papp_log("Descent 2: %s data in %s, free PSRAM %u KB, internal %u KB\n", full ? "full" : "demo",
             P4_DATA_DIR, (unsigned)(papp_mem_free_size(PAPP_MEM_LARGE) / 1024),
             (unsigned)(papp_mem_free_size(PAPP_MEM_FAST) / 1024));

    /* the launcher's arguments after the app name go to the engine (e.g. -nosound) */
    static const char *args[16];
    int n = 0;
    args[n++] = "descent2";
    for (int i = 1; i < argc && n < 15; i++) args[n++] = argv[i];
    args[n] = NULL;
    int rc = D_DescentMain(n, args);
    p4_shutdown();
    return rc;
}
