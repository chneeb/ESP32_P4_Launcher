#pragma once
#include <stdbool.h>
bool usb_storage_supported(void);
bool usb_storage_requested(void);
void usb_storage_request_restart(void);
void usb_storage_run(void);
