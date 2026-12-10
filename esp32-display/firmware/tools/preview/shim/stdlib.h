#pragma once
#include <stddef.h>
void *malloc(size_t);
void free(void *);
static inline long labs(long v) { return v < 0 ? -v : v; }
static inline int abs(int v) { return v < 0 ? -v : v; }
