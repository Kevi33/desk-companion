// Minimale C-Laufzeit für die WebAssembly-Vorschau: Speicher, Zeichenketten, einfache Mathematik.
// sin/cos/pow & Co. kommen als Import aus JavaScript (Math.*), siehe run.mjs.
#include <stddef.h>
#include <stdint.h>

void *memset(void *d, int c, size_t n)
{
    __builtin_memset(d, c, n);   // mit -mbulk-memory: memory.fill
    return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
    __builtin_memcpy(d, s, n);   // memory.copy
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    __builtin_memmove(d, s, n);  // memory.copy kann überlappen
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++) {
        if (*x != *y) return *x - *y;
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
    }
    return 0;
}

char *strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++)) {}
    return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}

float floorf(float x) { return __builtin_floorf(x); }
float ceilf(float x) { return __builtin_ceilf(x); }
float fabsf(float x) { return __builtin_fabsf(x); }
float sqrtf(float x) { return __builtin_sqrtf(x); }
double floor(double x) { return __builtin_floor(x); }
double ceil(double x) { return __builtin_ceil(x); }
double fabs(double x) { return __builtin_fabs(x); }
double sqrt(double x) { return __builtin_sqrt(x); }
float fminf(float a, float b) { return a != a ? b : (b != b ? a : (a < b ? a : b)); }
float fmaxf(float a, float b) { return a != a ? b : (b != b ? a : (a > b ? a : b)); }
double fmin(double a, double b) { return a != a ? b : (b != b ? a : (a < b ? a : b)); }
double fmax(double a, double b) { return a != a ? b : (b != b ? a : (a > b ? a : b)); }
long lroundf(float x) { return (long)(x < 0 ? __builtin_ceilf(x - 0.5f) : __builtin_floorf(x + 0.5f)); }
double round(double x) { return x < 0 ? __builtin_ceil(x - 0.5) : __builtin_floor(x + 0.5); }
long lround(double x) { return (long)round(x); }
long long llround(double x) { return (long long)round(x); }

// Speicher: einfacher Stapel-Allokator ab __heap_base (die Vorschau gibt nie etwas frei)
extern unsigned char __heap_base;
static uintptr_t heap_top;

void *malloc(size_t n)
{
    if (!heap_top) heap_top = (uintptr_t)&__heap_base;
    uintptr_t p = (heap_top + 15) & ~(uintptr_t)15;
    heap_top = p + n;
    if (heap_top > __builtin_wasm_memory_size(0) * 65536u) {
        __builtin_wasm_memory_grow(0, (heap_top >> 16) + 1 - __builtin_wasm_memory_size(0));
    }
    return (void *)p;
}

void free(void *p) { (void)p; }

void *heap_caps_malloc(size_t n, unsigned caps)
{
    (void)caps;
    return malloc(n);
}
