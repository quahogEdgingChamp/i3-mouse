/* Renders the app icon into an .ico file, from the same drawing the app uses
 * (draw_app_icon in src/windows/draw.c):
 *
 *   make-icon FILE.ico
 *
 * The Windows twin of packaging/linux/make-icons.c. Sizes up to 64 are stored
 * as plain bitmaps, which every part of Windows reads, and 256 as a PNG. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/windows/draw.h"

static const int SIZES[] = {16, 20, 24, 32, 40, 48, 64, 256};
#define COUNT ((int)(sizeof SIZES / sizeof SIZES[0]))

typedef struct { unsigned char *data; size_t len; } blob;

static void put(unsigned char *p, unsigned v, int bytes)
{
    for (int i = 0; i < bytes; i++) p[i] = (unsigned char)(v >> (8 * i));
}

/* A DIB as icons hold it: twice the height, bottom row first, straight alpha,
 * then a mask of one bit per pixel that the alpha channel makes redundant. */
static blob bitmap(const canvas *c)
{
    int n = c->w, mask = (n + 31) / 32 * 4 * n;
    blob b = {calloc(1, (size_t)(40 + n * n * 4 + mask)), (size_t)(40 + n * n * 4 + mask)};
    if (!b.data) return b;
    put(b.data, 40, 4);
    put(b.data + 4, (unsigned)n, 4);
    put(b.data + 8, (unsigned)(2 * n), 4);
    put(b.data + 12, 1, 2);
    put(b.data + 14, 32, 2);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            uint32_t p = c->bits[(n - 1 - y) * n + x], a = p >> 24, out = 0;
            for (int s = 0; a && s < 24; s += 8) {
                uint32_t v = ((p >> s & 0xff) * 255 + a / 2) / a;
                out |= (v > 255 ? 255 : v) << s;
            }
            put(b.data + 40 + (y * n + x) * 4, out | a << 24, 4);
        }
    return b;
}

static blob png(canvas *c, const char *path)
{
    char tmp[1024];
    wchar_t w[1024];
    blob b = {NULL, 0};
    snprintf(tmp, sizeof tmp, "%s.png", path);
    MultiByteToWideChar(CP_ACP, 0, tmp, -1, w, 1024);
    if (!canvas_save_png(c, w)) return b;
    FILE *f = fopen(tmp, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        b.len = (size_t)ftell(f);
        rewind(f);
        b.data = malloc(b.len);
        if (b.data && fread(b.data, 1, b.len, f) != b.len) b.len = 0;
        fclose(f);
    }
    remove(tmp);
    return b;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: make-icon FILE.ico\n");
        return 2;
    }
    unsigned char head[6 + 16 * COUNT] = {0};
    blob images[COUNT];
    size_t at = sizeof head;
    put(head + 2, 1, 2);
    put(head + 4, COUNT, 2);
    for (int i = 0; i < COUNT; i++) {
        canvas c;
        if (!canvas_open(&c, SIZES[i], SIZES[i])) return 1;
        draw_app_icon(c.g, 0, 0, SIZES[i], 24);
        GdipFlush(c.g, FlushIntentionSync);
        images[i] = SIZES[i] > 64 ? png(&c, argv[1]) : bitmap(&c);
        canvas_close(&c);
        if (!images[i].len || !images[i].data) return 1;
        unsigned char *e = head + 6 + 16 * i;
        e[0] = e[1] = (unsigned char)SIZES[i];      /* 256 is written as 0 */
        put(e + 4, 1, 2);
        put(e + 6, 32, 2);
        put(e + 8, (unsigned)images[i].len, 4);
        put(e + 12, (unsigned)at, 4);
        at += images[i].len;
    }
    FILE *f = fopen(argv[1], "wb");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    bool ok = fwrite(head, sizeof head, 1, f) == 1;
    for (int i = 0; i < COUNT; i++) ok &= fwrite(images[i].data, images[i].len, 1, f) == 1;
    return fclose(f) == 0 && ok ? 0 : 1;
}
