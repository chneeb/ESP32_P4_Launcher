# First-start setup: plan

A board flashed fresh, with an empty SD card (or USB drive), takes the user through a setup: storage, time zone,
network, clock, launcher update, then the apps, emulators, games and free game data they pick. Today the user has to
copy `SDcard/` from GitHub onto the card by hand and find **Install all** in the Store.

Status (2026-12-18): steps 1-4 built (launcher/main/setup.c) and tested on the 7" v3 with its own card, setup opened
over DevLink: every screen; the launcher update from a local test server (restart, then on at Choose from
config/setup_resume.txt); Choose and Install from a local test catalogue (a failed item, Try again); step 4: every
screen walked with an injected gamepad (D-pad, A, B) and the time zone with injected keys. A first install on a
fresh 7" v1 (card without apps or config/) by touch: setup opened by itself, joined a network from setup, installed
the 11 Tools. That run waited 4.5 min on "Reading the app list..." (the Store's first read also saves all 90 icons,
~2.5 s each): now the list shows once the catalogue is read, and installs picked meanwhile wait for the icons
("Getting the app icons first... N%"). Not yet tested: the "insert a card" wait, Cancel during installs, the
4.3" / Tab5 / 3.5" screens. The live catalogue has no data packs yet (Choose shows no "Free game data" row): they go
to the Store with 0.50.

## The flow

```
 1 Welcome           "Let's set up your board"                     [Start]  [Skip setup]
 2 Storage           no card: "Insert an SD card or a USB drive" (waits, both are hot-plugged)
                     SD and USB both there: "Where should apps go?" SD / USB
 3 (no screen)       folders created on that volume, a line on the next screen says so
 4 Time zone         the existing list (lx_net_tz_*)                [Next]
 5 Network           Ethernet cable in: skipped, "Connected by cable"
                     else the Wi-Fi list + password keyboard        [Next]  [Skip: no network]
 6 Clock             network: set from the internet, shown, no input; NTP fails within 15 s, or no network:
                     the existing "Date and time" screen (boards with BSP_CAP_RTC keep it; others are told it is
                     lost at power off)
 7 Launcher update   only if the server has a newer launcher: "Install 0.xx first? Apps may need it"
                     [Install] (restarts, setup resumes at 8)  [Not now]
 8 Choose            groups with a tick box each, one line per item inside (name, size):
                     Tools (ticked), Emulators, Games, Free game data, Education, Community (unticked)
                     "Total 41 MB, 28.9 GB free"                    [Install]  [Back]
 9 Install           one queue, per item: waiting / downloading 43% / done / failed;
                     [Cancel] keeps what is done; a failure is skipped, listed at the end with [Try again]
10 Done              tips: ROMs go to roms/<system> (folders made), copy files from a PC with Settings ->
                     Wi-Fi -> File manager, X or the left screen edge = menu in games, Settings -> Run setup again
                                                                    [Finish] -> home screen
```

Without a network, 7 to 9 are left out and 10 says "Run setup again once you have Wi-Fi". Back is offered on every
screen from 4 on. Touch, a gamepad (D-pad + A/B) and a USB keyboard work on every screen, like the rest of home.

Changes against the first idea ("clock -> Wi-Fi -> folders -> tools -> emulators/games/apps"), and why:
- **Network before clock:** NTP sets the clock seconds after joining; asking first makes most users type it for nothing.
  Only the time zone is asked before.
- **No HTTPS with a wrong clock:** the Store's downloads check certificates, which needs a date about right. Step 8
  is offered only with the clock set (NTP or by hand).
- **Folders are not a step:** nothing to choose. Made right after the storage choice, before any network.
- **Storage comes first:** without a card or drive there is nothing to set up; with both, the user picks.
- **Tools and the rest in one choice:** one screen, one queue, one progress list. Tools are ticked by default.
- **Launcher update before apps:** a board flashed from an old full image may run a launcher older than the apps need.
- **Free game data:** Doom, Quake and OpenTyrian start empty without their data. The Store gets data packs (below).

## When it starts

At boot, after the home screen is built and the card is mounted (home_start), setup opens when **all** of these hold:
- no `.papp` under `apps/` on the SD card or any USB drive (the home screen's own scan),
- no `config/setup.txt` on the SD card or a USB drive,
- the boot is not after a crash / panic / watchdog reset (the "At boot" app start uses the same test),
- no app was handed over to start (start at boot, open_app).

`config/setup.txt` is written when the user finishes **or skips**: `done=0.50.0` / `skipped=0.50.0`. A card that
already has ROMs but no apps still gets setup, starting from step 1, so Skip is one press away.
Settings gets **Run setup again** (any time, any card). DevLink gets `setup run` (test aid, see Testing).

No card at boot: step 2 waits for one. Taking the card out during setup goes back to step 2; the
steps done so far (time zone, network) are kept.

## Folders (step 3)

On the chosen volume, created when missing, never removed or emptied:
`apps/`, `config/`, `saves/`, `roms/` and one folder per emulator: `a26 a78 a800 col doom duke3d gb gba gbc gen gg
lynx neogeo nes pce quake sms snes spectrum` (the list in `SDcard/roms`, one table in `setup.c`). A new emulator adds
its folder to that table. `tyrian/data` is made by the OpenTyrian data pack.

## Free game data in the Store

apps.json gets a `data` list, like `apps`:
`{"id":"data.doom1","name":"Doom shareware episode","for":"game.doom","folder":"roms/doom","url","size","sha256","version"}`.
- A pack is a zip (stored or deflate). The launcher unpacks it with `lx_zip` (central directory + the ROM's tinfl,
  already in `components/lx_common`) into `folder` on the install volume, file by file, through `lx_file_fast_io`.
  Files already there with the same size are skipped (an update never overwrites a save or a user file of another size).
- First packs: `data.doom1` (doom1.wad, 4 MB), `data.quake1` (id1/pak0.pak, 18 MB), `data.tyrian21` (Tyrian 2.1
  freeware, 6 MB), `data.gngeo` (roms/neogeo/gngeo_data.zip as is; the Neo Geo BIOS stays the user's).
  All four are freely redistributable (shareware / freeware licences, kept in the zip as their own text files).
- `tools/make_apps_release.py` builds them from `SDcard/` (`DATA` table there) and uploads them to the "apps" release.
- The Store shows them in a **Game data** tab too, so users who skip setup find them.
- An app whose `store.json` entry names a pack (`"data":"data.doom1"`) gets it ticked with the app in step 8.

ROMs, BIOS files and commercial data are never offered.

## Code

- **`launcher/main/setup.c` (new) + `setup.h`:** the screens (LVGL, same style and focus handling as home.c: `focus_add`,
  `label`, C_* colours; those move to `home_ui.h` where they are still static), the state machine, `setup_wanted()`,
  `setup_open(int from_step)`, `setup_tick()` (called from home_task beside `store_tick`).
- **Reused as they are:** `lx_net_scan/_scan_results/_connect/_restore`, `lx_net_tz_*`, `lx_net_time_sync`,
  `lx_update_online_check/_download/_version`, the Wi-Fi password keyboard and the clock screen of home.c (opened
  from setup, they come back to it: an `on_close` callback on each).
- **store.c:** the install queue (`s_queue`, `install_add`, `install_next`) becomes `store_queue_add(id)` /
  `store_queue_state(id, &percent)` / `store_queue_busy()` in `home_ui.h`, used by both the Store and setup;
  `app_storage()` is what step 2 sets (`store_set_root("/usb/apps")`).
- **lx_appstore:** parse the `data` list (`lx_appstore_data_count/_data(i)`), `lx_appstore_install_data(i, root)`
  (download to a temp file on the volume, check sha256, unpack, delete the temp file).
- **home.c:** home_start calls `setup_wanted()`; Settings gets "Run setup again"; the empty-card note on the home
  screen ("No apps on the SD card yet") gets a **Set up** button.
- **lx_devlink:** `setup run|state` (`papp_dev.py setup run [--step N]`).
- Memory: setup's screens are built when opened and deleted when closed (LVGL in PSRAM, so no internal RAM cost after).

## Steps

1. **Store queue shared + data packs.** store.c queue API; apps.json `data`; lx_appstore download + unpack;
   make_apps_release builds and publishes the four packs; Store "Game data" tab. Testable alone: install Doom data
   from the Store.
2. **Setup screens, without downloads:** setup.c, steps 1-6 and 10, `config/setup.txt`, start test at boot,
   Settings entry, DevLink `setup run`.
3. **Update and install steps:** 7-9 on the shared queue; resume after the launcher-update restart (step number
   kept in RTC memory, as the boot breadcrumbs are).
4. **Polish:** gamepad / keyboard focus on every screen, texts, README "Getting started" rewritten (copying `SDcard/`
   becomes optional). No portrait layouts needed: the launcher's screens are landscape on every board (lx_comp
   rotates), at least 768x512 (3.5": 768x512, 4.3": 800x480, Tab5: 1280x720), and setup follows ui_dx / ui_dy.
   Done: A on the time zone goes on; "Other network" opens the list with the first row focused, the focused row is
   blue (the ring alone was faint on the white rows), B there goes back to the "Connected" summary; no "Skip: no
   network" while connected; a stale focus ring on Back (focus cleared before it was dropped) fixed.

Release: steps 1-4 in one launcher version (0.50); the data packs go to the Store first (an older launcher ignores
the `data` key: check the `format` handling in lx_appstore before publishing).

## Testing

The boards here hold the user's own cards: **no test may wipe or format them.**
- `papp_dev.py setup run` runs the whole flow on the card as it is: folders are only added, installed apps are
  shown as installed and skipped, data packs skip existing files. Afterwards the card is compared with a snapshot
  (`build/night/snap.py`) and only the expected new folders may appear.
- A real fresh start needs an **empty spare card or USB stick** (ask the user for one; never empty a card ourselves).
- Cases: no card at boot, card pulled during step 9, network skipped, NTP blocked (wrong DNS) -> manual clock,
  launcher update restart in the middle, power cut during install (run setup again: only the missing items),
  a full card (step 8 shows the space and refuses), SD + USB both present, Ethernet on the 7" v1 new panel.
- Boards: 7" v1 and v3 (landscape 1024x600), Tab5 or 4.3" for the portrait layout.

## Open questions

- Should step 8 also offer the community apps, or only after setup (they are third-party code)? Plan: shown,
  unticked, with "by <author>" on each line.
- Bluetooth pad / speaker pairing as an optional step after 6? Left out for now: Settings has it.
