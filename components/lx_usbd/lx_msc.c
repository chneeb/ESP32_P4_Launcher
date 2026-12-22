/* TinyUSB MSC backend. The card has no mounted filesystem on the device.
 * All callbacks run from the single USB polling task. Writes are synchronous (through diskio_sdmmc:
 * its 4-bit -> 1-bit recovery);
 * the only buffer is a DMA-capable bounce buffer, never a write-back cache. */
#include "lx_msc.h"
#include "esp_heap_caps.h"
#include "tusb.h"
#include <string.h>
#include <stdint.h>
#include <limits.h>

#define SECTOR 512u
#define BLOCKS 8u
static sdmmc_card_t *s_card;
static uint8_t *s_buf;
static bool s_ejected, s_failed, s_write_pending;
static uint32_t s_write_generation; /* all access is on the USB polling task */

esp_err_t lx_msc_prepare(sdmmc_card_t *card)
{
    if (!card || card->csd.sector_size != SECTOR || !card->csd.capacity ||
        (uint64_t)card->csd.capacity > UINT32_MAX) return ESP_ERR_NOT_SUPPORTED;
    s_buf = heap_caps_aligned_alloc(128, SECTOR * BLOCKS, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_buf) return ESP_ERR_NO_MEM;
    s_card = card;
    s_ejected = s_failed = s_write_pending = false;
    s_write_generation = 0;
    return ESP_OK;
}

void lx_msc_release(void)
{
    heap_caps_free(s_buf);
    s_buf = NULL;
    s_card = NULL;
}

bool lx_msc_ejected(void) { return s_ejected; }

/* Observe complete WRITE10 commands, not just individual SDMMC writes. Even
 * if a whole command fits in one USB poll, the generation records activity. */
bool lx_msc_activity(uint32_t *generation, bool *failed)
{
    *generation = s_write_generation;
    *failed = s_failed;
    return s_write_pending;
}

void lx_msc_host_disconnected(void)
{
    /* A lost/reset transport can abandon a command without its completion
     * callback. No SD write is executing here (all transfers are synchronous).
     * This is NOT a successful host eject or a guarantee of data integrity. */
    if (s_write_pending) {
        s_write_pending = false;
        ++s_write_generation;
    }
}

static bool ready(uint8_t lun)
{
    if (lun) return false;
    if (!s_card || s_ejected || s_failed) {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0);
        return false;
    }
    return true;
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor[8], uint8_t product[16], uint8_t rev[4])
{
    (void)lun;
    memcpy(vendor, "P4      ", 8);
    memcpy(product, "SD Card         ", 16);
    memcpy(rev, "1.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) { return ready(lun); }
bool tud_msc_is_writable_cb(uint8_t lun) { return ready(lun); }

void tud_msc_capacity_cb(uint8_t lun, uint32_t *count, uint16_t *size)
{
    *count = ready(lun) ? s_card->csd.capacity : 0;
    *size = SECTOR;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power, bool start, bool eject)
{
    (void)power;
    if (lun) return false;
    if (eject && !start) s_ejected = true;
    /* Don't allow a host to reload an explicitly ejected card. */
    return !start || ready(lun);
}

static int32_t transfer(uint8_t lun, uint32_t lba, uint32_t offset,
                        void *buffer, uint32_t size, bool write)
{
    if (!ready(lun)) return -1;
    uint64_t pos = (uint64_t)lba * SECTOR + offset;
    uint64_t end = (uint64_t)s_card->csd.capacity * SECTOR;
    if (size > INT32_MAX || pos > end || size > end - pos) {
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0);
        return -1;
    }
    uint8_t *p = buffer;
    uint32_t left = size;
    while (left) {
        size_t sector = pos / SECTOR;
        size_t skip = pos % SECTOR;
        size_t n = left < SECTOR - skip ? left : SECTOR - skip;
        size_t blocks = 1;
        if (!skip && left >= SECTOR) {
            blocks = left / SECTOR;
            if (blocks > BLOCKS) blocks = BLOCKS;
            n = blocks * SECTOR;
        }
        esp_err_t err = ESP_OK;
        if (!write || skip || n != blocks * SECTOR)
            err = ff_sdmmc_card_read(s_card, s_buf, sector, blocks);
        if (err == ESP_OK && write) {
            memcpy(s_buf + skip, p, n);
            err = ff_sdmmc_card_write(s_card, s_buf, sector, blocks);
        } else if (err == ESP_OK) {
            memcpy(p, s_buf + skip, n);
        }
        if (err != ESP_OK) {
            s_failed = true; /* card removed or failed: never reuse stale geometry */
            tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, write ? 0x0c : 0x11, 0);
            return -1;
        }
        pos += n;
        p += n;
        left -= n;
    }
    return size;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buf, uint32_t size)
{
    return transfer(lun, lba, offset, buf, size, false);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buf, uint32_t size)
{
    if (!lun && s_card && !s_ejected && !s_failed) {
        s_write_pending = true;
        ++s_write_generation;
    }
    return transfer(lun, lba, offset, buf, size, true);
}

void tud_msc_write10_complete_cb(uint8_t lun)
{
    /* TinyUSB calls this once the WRITE10 command/status phase completes.
     * Do not clear the flag between the individual data callbacks. */
    if (!lun && s_write_pending) {
        s_write_pending = false;
        ++s_write_generation;
    }
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const cmd[16], void *buf, uint16_t size)
{
    (void)buf; (void)size;
    /* SYNCHRONIZE CACHE(10)/(16): there is no deferred write cache. */
    if (cmd[0] == 0x35 || cmd[0] == 0x91) return ready(lun) ? 0 : -1;
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0);
    return -1;
}
