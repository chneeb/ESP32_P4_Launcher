#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>
typedef struct { struct { uint64_t capacity; unsigned sector_size; } csd; } sdmmc_card_t;
