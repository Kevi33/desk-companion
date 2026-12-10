// PNG: Base64 -> Chunks -> Inflate (wie zlib, nach dem Vorbild von „puff“) -> Filter rückgängig -> RGBA.
#include "png_tiny.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

// ------------------------------------------------------------ Base64
static int b64v(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

static size_t b64_decode(const char *s, uint8_t *out, size_t cap)
{
    uint32_t acc = 0;
    int bits = 0;
    size_t n = 0;
    for (; *s; s++) {
        int v = b64v(*s);
        if (v < 0) continue;   // '=', Zeilenumbrüche
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n < cap) out[n] = (uint8_t)(acc >> bits);
            n++;
        }
    }
    return n;
}

// ------------------------------------------------------------ Inflate
typedef struct {
    const uint8_t *src, *end;
    uint32_t bitbuf;
    int bitcnt;
    uint8_t *out;
    size_t olen, ocap;
    bool err;
} inf_t;

typedef struct {
    uint16_t count[16];
    uint16_t sym[320];
} huff_t;

static int bits(inf_t *d, int need)
{
    uint32_t v = d->bitbuf;
    while (d->bitcnt < need) {
        if (d->src >= d->end) {
            d->err = true;
            return 0;
        }
        v |= (uint32_t)(*d->src++) << d->bitcnt;
        d->bitcnt += 8;
    }
    d->bitbuf = v >> need;
    d->bitcnt -= need;
    return (int)(v & ((1u << need) - 1));
}

static void build(huff_t *h, const uint8_t *len, int n)
{
    uint16_t offs[16];
    memset(h->count, 0, sizeof(h->count));
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + h->count[i];
    for (int i = 0; i < n; i++)
        if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
}

static int decode(inf_t *d, const huff_t *h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= bits(d, 1);
        int count = h->count[len];
        if (code - count < first) return h->sym[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    d->err = true;
    return 0;
}

static const uint16_t LBASE[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t LEXT[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t DBASE[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
                                   4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t DEXT[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static void put(inf_t *d, uint8_t b)
{
    if (d->olen >= d->ocap) {
        d->err = true;
        return;
    }
    d->out[d->olen++] = b;
}

static void codes(inf_t *d, const huff_t *lc, const huff_t *dc)
{
    for (;;) {
        int sym = decode(d, lc);
        if (d->err) return;
        if (sym < 256) {
            put(d, (uint8_t)sym);
        } else if (sym == 256) {
            return;
        } else {
            sym -= 257;
            if (sym >= 29) {
                d->err = true;
                return;
            }
            int len = LBASE[sym] + bits(d, LEXT[sym]);
            int ds = decode(d, dc);
            if (ds >= 30) {
                d->err = true;
                return;
            }
            size_t dist = (size_t)(DBASE[ds] + bits(d, DEXT[ds]));
            if (d->err || dist > d->olen) {
                d->err = true;
                return;
            }
            while (len-- > 0 && !d->err) put(d, d->out[d->olen - dist]);
        }
        if (d->err) return;
    }
}

static int inflate_zlib(const uint8_t *src, size_t n, uint8_t *out, size_t cap, size_t *olen)
{
    if (n < 2 || (src[0] & 0x0F) != 8) return -1;
    inf_t d = {.src = src + 2, .end = src + n, .out = out, .ocap = cap};
    static huff_t lc, dc;
    int last;
    do {
        last = bits(&d, 1);
        int type = bits(&d, 2);
        if (d.err) return -1;
        if (type == 0) {   // ungepackt
            d.bitbuf = 0;
            d.bitcnt = 0;
            if (d.end - d.src < 4) return -1;
            unsigned len = d.src[0] | (d.src[1] << 8);
            d.src += 4;
            if ((size_t)(d.end - d.src) < len) return -1;
            while (len--) put(&d, *d.src++);
        } else if (type == 1) {   // feste Codes
            uint8_t l[320];
            int i = 0;
            for (; i < 144; i++) l[i] = 8;
            for (; i < 256; i++) l[i] = 9;
            for (; i < 280; i++) l[i] = 7;
            for (; i < 288; i++) l[i] = 8;
            build(&lc, l, 288);
            for (i = 0; i < 30; i++) l[i] = 5;
            build(&dc, l, 30);
            codes(&d, &lc, &dc);
        } else if (type == 2) {   // eigene Codes
            static const uint8_t ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            int nlen = bits(&d, 5) + 257, ndist = bits(&d, 5) + 1, ncode = bits(&d, 4) + 4;
            if (nlen > 286 || ndist > 30) return -1;
            uint8_t l[320] = {0};
            for (int i = 0; i < ncode; i++) l[ORDER[i]] = (uint8_t)bits(&d, 3);
            build(&lc, l, 19);
            int i = 0;
            while (i < nlen + ndist && !d.err) {
                int sym = decode(&d, &lc);
                if (sym < 16) {
                    l[i++] = (uint8_t)sym;
                } else {
                    int rep, val = 0;
                    if (sym == 16) {
                        if (i == 0) return -1;
                        val = l[i - 1];
                        rep = 3 + bits(&d, 2);
                    } else if (sym == 17) {
                        rep = 3 + bits(&d, 3);
                    } else {
                        rep = 11 + bits(&d, 7);
                    }
                    if (i + rep > nlen + ndist) return -1;
                    while (rep--) l[i++] = (uint8_t)val;
                }
            }
            if (d.err) return -1;
            build(&lc, l, nlen);
            build(&dc, l + nlen, ndist);
            codes(&d, &lc, &dc);
        } else {
            return -1;
        }
        if (d.err) return -1;
    } while (!last);
    *olen = d.olen;
    return 0;
}

// ------------------------------------------------------------ PNG
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
}

int png_decode_b64(const char *b64, uint8_t *rgba, int maxw, int maxh, int *wo, int *ho)
{
    size_t cap = strlen(b64) * 3 / 4 + 4;
    uint8_t *png = malloc(cap), *idat = malloc(cap), *raw = NULL;
    int rc = -1;
    if (!png || !idat) goto out;
    size_t n = b64_decode(b64, png, cap);
    static const uint8_t SIG[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (n < 33 || memcmp(png, SIG, 8) != 0) goto out;
    int w = 0, h = 0, depth = 0, ctype = 0;
    uint8_t pal[256][4];
    memset(pal, 255, sizeof(pal));
    size_t ni = 0, pos = 8;
    while (pos + 12 <= n) {
        uint32_t len = be32(png + pos);
        const uint8_t *type = png + pos + 4, *data = png + pos + 8;
        if (len > n - pos - 12) goto out;
        if (!memcmp(type, "IHDR", 4) && len >= 13) {
            w = (int)be32(data);
            h = (int)be32(data + 4);
            depth = data[8];
            ctype = data[9];
            if (data[12] != 0) goto out;   // kein Interlace
        } else if (!memcmp(type, "PLTE", 4)) {
            for (uint32_t i = 0; i < len / 3 && i < 256; i++) {
                pal[i][0] = data[i * 3];
                pal[i][1] = data[i * 3 + 1];
                pal[i][2] = data[i * 3 + 2];
            }
        } else if (!memcmp(type, "tRNS", 4) && ctype == 3) {
            for (uint32_t i = 0; i < len && i < 256; i++) pal[i][3] = data[i];
        } else if (!memcmp(type, "IDAT", 4)) {
            memcpy(idat + ni, data, len);
            ni += len;
        } else if (!memcmp(type, "IEND", 4)) {
            break;
        }
        pos += 12 + len;
    }
    int bpp = ctype == 6 ? 4 : ctype == 2 ? 3 : ctype == 4 ? 2 : 1;
    if (depth != 8 || w <= 0 || h <= 0 || w > maxw || h > maxh || (ctype != 0 && ctype != 2 && ctype != 3 && ctype != 4 && ctype != 6))
        goto out;
    size_t stride = (size_t)w * bpp, rsize = (stride + 1) * h, olen = 0;
    raw = malloc(rsize);
    if (!raw || inflate_zlib(idat, ni, raw, rsize, &olen) != 0 || olen < rsize) goto out;
    // Filter rückgängig machen (in place, Zeile für Zeile)
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + y * (stride + 1), f = row[0], *cur = row + 1;
        const uint8_t *prev = y > 0 ? raw + (y - 1) * (stride + 1) + 1 : NULL;
        for (size_t x = 0; x < stride; x++) {
            int a = x >= (size_t)bpp ? cur[x - bpp] : 0, b = prev ? prev[x] : 0, c = (prev && x >= (size_t)bpp) ? prev[x - bpp] : 0;
            int v = cur[x];
            switch (f) {
                case 1: v += a; break;
                case 2: v += b; break;
                case 3: v += (a + b) >> 1; break;
                case 4: v += paeth(a, b, c); break;
                default: break;
            }
            cur[x] = (uint8_t)v;
        }
    }
    for (int y = 0; y < h; y++) {
        const uint8_t *s = raw + y * (stride + 1) + 1;
        uint8_t *d = rgba + (size_t)y * w * 4;
        for (int x = 0; x < w; x++, d += 4) {
            const uint8_t *p = s + x * bpp;
            switch (ctype) {
                case 6: memcpy(d, p, 4); break;
                case 2: d[0] = p[0]; d[1] = p[1]; d[2] = p[2]; d[3] = 255; break;
                case 4: d[0] = d[1] = d[2] = p[0]; d[3] = p[1]; break;
                case 3: memcpy(d, pal[p[0]], 4); break;
                default: d[0] = d[1] = d[2] = p[0]; d[3] = 255; break;
            }
        }
    }
    *wo = w;
    *ho = h;
    rc = 0;
out:
    free(png);
    free(idat);
    free(raw);
    return rc;
}
