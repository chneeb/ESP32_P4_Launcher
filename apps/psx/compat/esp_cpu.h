/* PAPP port shim: the bits of esp_cpu.h the PCSX port uses */
#pragma once
#include <stdint.h>
static inline uint32_t esp_cpu_get_cycle_count(void) { uint32_t c; __asm__ volatile("rdcycle %0" : "=r"(c)); return c; }
static inline int esp_cpu_get_core_id(void) { int id; __asm__ volatile("csrr %0, mhartid" : "=r"(id)); return id; }
