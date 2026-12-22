/* lx_usbd: the board's USB device port as an app's USB HID device (papp_abi.h, HIDD). */
#pragma once
#include "papp_abi.h"

extern const papp_if_hidd_t lx_if_hidd;
/* At the end of an app's run: the port goes back to the launcher's USB serial/JTAG link. */
void lx_usbd_end_run(void);

/* Native USB storage: only in the isolated boot, with FAT detached. USB task
 * calls are driven by the caller, so stop cannot race a block transfer. */
#include "esp_err.h"
#include "sdmmc_cmd.h"
esp_err_t lx_usbd_msc_start(sdmmc_card_t *card);
void lx_usbd_msc_poll(void);
void lx_usbd_msc_stop(void);
bool lx_usbd_msc_connected(void);
bool lx_usbd_msc_ejected(void);
/* Observed WRITE10 activity: pending until command completion, generation
 * changes on chunks/completion/interruption. Not a host cache status. */
bool lx_usbd_msc_activity(uint32_t *generation, bool *failed);
