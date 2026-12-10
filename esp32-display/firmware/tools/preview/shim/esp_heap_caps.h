#pragma once
#include <stddef.h>
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_8BIT 0
#define MALLOC_CAP_INTERNAL 0
void *heap_caps_malloc(size_t n, unsigned caps);
static inline void heap_caps_free(void *p) { (void)p; }   // Bump-Speicher: Freigeben ist hier egal
