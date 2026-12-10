// Ersatz-math.h für die WebAssembly-Vorschau (kein libc). Umsetzung in shim.c bzw. als Import aus JavaScript.
#pragma once
#define NAN (__builtin_nanf(""))
#define INFINITY (__builtin_inff())
#define M_PI 3.14159265358979323846
#define isnan(x) __builtin_isnan(x)
float floorf(float), ceilf(float), fabsf(float), sqrtf(float), fminf(float, float), fmaxf(float, float);
double floor(double), ceil(double), fabs(double), sqrt(double), fmin(double, double), fmax(double, double);
float sinf(float), cosf(float), powf(float, float), expf(float), atan2f(float, float), fmodf(float, float);
double sin(double), cos(double), pow(double, double), fmod(double, double), atan2(double, double);
long lroundf(float);
double round(double);
long lround(double);
long long llround(double);
double cbrt(double), acos(double), asin(double), tan(double), exp(double), log(double), atan(double), hypot(double, double);
float acosf(float), asinf(float), tanf(float), logf(float), atanf(float), hypotf(float, float);
