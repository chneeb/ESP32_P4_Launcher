# USB SD Storage

Settings → USB SD → Start (Guition 4.3" and 7", v1.x and v3.x chips, M5Stack Tab5). Connect the PC
to the board's DevLink USB-C port (USB Serial/JTAG). The launcher closes the card and restarts once
into an isolated USB drive mode: only the display, touch, the SD card and the full-speed USB device
controller are used. The normal launcher, its file users, the network and the USB host do not start,
so nothing on the board can touch the card while the PC owns it.

Eject the drive in the PC's operating system: the PC sends SCSI START STOP UNIT (eject) and 3 s later
the board restarts into the normal launcher and mounts the card again. The green Ejected status is shown
during that interval. The red Writing indicator covers an observed WRITE10 command, including gaps
between its data chunks, and another 750 ms after completion; the amber Idle indicator means no
recent device-side write, not that the host has flushed its caches.

Holding Return to Launcher for two seconds is the manual fallback, e.g. for hosts that safely remove a
drive without sending START STOP UNIT. Finish all transfers and safely remove the drive in the host OS
where possible. The button fills during the hold. A write, a link change, releasing the touch or moving
outside the button cancels it. When a write or link change interrupts the hold, release and press again
after the screen is idle. No USB polling callbacks race the actual teardown. A command the host has
not sent yet (including delayed cached writes) cannot be detected by the P4. A disconnect or suspend
is not taken as a safe eject, and this feature is not a reason to unplug during transfers.

This mode exposes one initialized card per boot; do not hot-swap the SD card while it is active.
After returning to the launcher, use the normal SD unmount procedure before replacing it.

- Full-speed USB: about 1 MB/s at best. Fine for configs, saves and ROMs; slow for gigabytes
  (the Wi-Fi file manager or a card reader is faster for those).
- Only cards the launcher can already mount (FAT32 or exFAT, 512-byte sectors). Nothing is formatted.
- The card runs at the bus width it starts with: the 4-bit -> 1-bit fallback of the normal launcher
  (components/fatfs/diskio_sdmmc.c) is not used here, so a card that times out shows as failed on
  the PC; restart normally and use the card there.
- Not offered on boards where it has not been tried: Elecrow (DevLink on a UART bridge), Waveshare
  3.5" / 7B. usb_storage_supported() in launcher/main/usb_storage.c is the list.
- USB IDs: Espressif's VID 0x303A with PID 0x82F1, next to HID device mode's 0x82F0 (lx_usbd). Neither
  is registered with Espressif's usb-pids list yet; a separate PID keeps Windows from reusing the HID
  mode's cached driver for the drive.

## Code

- launcher/main/usb_storage.c: the one-shot request (RTC memory + software reset), the isolated boot
  (app_main runs it right after bsp_init, before the C6 or any file user), the screen and the hold. usb_storage_guard.h tracks activity and uninterrupted touch timing.
- components/lx_usbd/lx_msc.c: TinyUSB MSC callbacks on the raw card (sdmmc_read/write_sectors through
  a 4 KB DMA bounce buffer, partial sectors read-modify-written, writes synchronous, errors latched).
  WRITE10 activity stays pending between callbacks until the command-complete callback; an interrupted
  transport clears an abandoned pending command without claiming a safe eject.
- components/fatfs/vfs/vfs_fat_sdmmc.c lx_fat_sdcard_detach_for_usb(): unmounts FatFS and the VFS path
  but keeps the card and the host (they belong to the USB boot until its restart).
- lx_devlink_prepare_storage_restart(): refuses while a PUT is open or an app runs, then answers every
  further command "restarting for USB storage".

## Validation

Host backend check (needs a host gcc):

    gcc -std=c11 -Wall -Wextra -Werror -Itests/host/msc_stubs -Icomponents/lx_usbd components/lx_usbd/lx_msc.c tests/host/msc_backend_test.c -o /tmp/p4_msc_test
    /tmp/p4_msc_test

    gcc -std=c11 -Wall -Wextra -Werror -Ilauncher/main tests/host/usb_storage_guard_test.c -o /tmp/p4_msc_guard
    /tmp/p4_msc_guard

This runs the callback code with mocked SDMMC and TinyUSB: unaligned and multi-sector reads/writes,
neighbouring bytes kept, DMA alignment, out-of-range rejection, command activity, interrupted transport,
eject and latched errors. The guard tests check a two-second hold, cancellation, fast and pending writes,
release-to-retry and connection changes. These are not USB or hardware tests.

Hardware checklist:
- Settings button and screen; the PC sees the drive with the right capacity.
- During a multi-megabyte copy on a spare card: red indicator and disabled hold. If a write starts
  during a hold, progress disappears immediately; holding through the write must not restart.
- After the write has finished: amber Idle, then a fresh two-second hold works as a manual fallback.
  On normal host eject, green Ejected is shown and the launcher returns automatically after 3 s.
- Copy / edit / rename / delete small and large files, compare SHA-256 from the PC before and after,
  eject, hold, and check the launcher lists the apps and files.
- Cancel, no card, a DevLink transfer or an app running (refused), repeated cycles, unplug without
  writes. Removal during a write can damage the file system on the PC's side: use a spare card.
- After returning: DevLink, an app using HID device mode, USB keyboard / drive, Wi-Fi.
