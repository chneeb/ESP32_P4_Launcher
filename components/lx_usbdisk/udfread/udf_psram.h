/* Forced into libudfread's sources (CMakeLists.txt): its allocations (descriptors, the directory
 * tree, read buffers) go to PSRAM. Without it each is a small malloc, and malloc under 16 KB lands
 * in internal RAM, which is short (SPIRAM_MALLOC_ALWAYSINTERNAL). free() handles both. */
#pragma once
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"

#define malloc(n)     heap_caps_malloc((n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define calloc(n, s)  heap_caps_calloc((n), (s), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define realloc(p, n) heap_caps_realloc((p), (n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
