#pragma once
#include <stdlib.h>
#define MALLOC_CAP_DMA 1
#define MALLOC_CAP_INTERNAL 2
static inline void *heap_caps_aligned_alloc(size_t a, size_t n, unsigned c) { (void)c; return aligned_alloc(a, n); }
#define heap_caps_free free
