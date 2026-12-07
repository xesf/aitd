/*
 * png.c - PNG pictures in and out, for a project's backgrounds.
 *
 * png_decode reads the PNG files a paint program writes: 8 bit grey,
 * RGB, palette, grey with alpha and RGBA, palette pictures of 1, 2 and 4
 * bits too, and 16 bit channels (their high byte), not interlaced.
 * Alpha is dropped. png_encode writes RGB with stored (not compressed)
 * deflate blocks: larger files, and no compressor to carry.
 */

#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "inflate.h"
#include "editor/png.h"

static u32 be32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);

    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

u8 *png_decode(const u8 *data, u32 size, int *width, int *height, const char **error)
{
    static const u8 signature[8] = { 137, 'P', 'N', 'G', 13, 10, 26, 10 };
    u32 at = 8, w = 0, h = 0, idat_size = 0, raw_size, got = 0;
    int depth = 0, type = -1, channels, bpp, stride, x, y, c;
    u8 palette[256 * 3], *idat = NULL, *raw = NULL, *rgb = NULL, *prev, *row;

    memset(palette, 0, sizeof(palette));
    *error = NULL;
    if (size < 8 || memcmp(data, signature, 8) != 0) {
        *error = "not a PNG file";
        return NULL;
    }
    while (at + 12 <= size) {
        u32 len = be32(data + at);
        const u8 *kind = data + at + 4, *body = data + at + 8;

        if (len > size - at - 12) {
            *error = "the file is cut short";
            break;
        }
        if (memcmp(kind, "IHDR", 4) == 0 && len >= 13) {
            w = be32(body);
            h = be32(body + 4);
            depth = body[8];
            type = body[9];
            if (body[12] != 0) {
                *error = "interlaced PNG files are not read; save it without interlacing";
                break;
            }
        } else if (memcmp(kind, "PLTE", 4) == 0) {
            memcpy(palette, body, len < sizeof(palette) ? len : sizeof(palette));
        } else if (memcmp(kind, "IDAT", 4) == 0) {
            u8 *bigger = realloc(idat, idat_size + len);

            if (bigger == NULL) {
                *error = "out of memory";
                break;
            }
            idat = bigger;
            memcpy(idat + idat_size, body, len);
            idat_size += len;
        } else if (memcmp(kind, "IEND", 4) == 0) {
            break;
        }
        at += 12 + len;
    }
    channels = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
    if (*error == NULL && (channels == 0 || w == 0 || h == 0 || w > 4096 || h > 4096
                           || (depth != 8 && depth != 16 && !(type == 3 && depth < 8))
                           || idat_size < 2)) {
        *error = "this kind of PNG is not read; save it as 8 bit RGB";
    }
    if (*error != NULL) {
        free(idat);
        return NULL;
    }
    bpp = channels * depth / 8;
    bpp = bpp < 1 ? 1 : bpp;
    stride = (int)((w * (u32)channels * (u32)depth + 7) / 8);
    raw_size = h * (u32)(stride + 1);
    raw = malloc(raw_size);
    rgb = malloc((size_t)w * h * 3);
    prev = calloc((size_t)stride, 1);
    /* a zlib stream: two bytes of head, then raw deflate */
    if (raw == NULL || rgb == NULL || prev == NULL
        || !inflate_raw(idat + 2, idat_size - 2, raw, raw_size, &got) || got < raw_size) {
        *error = raw == NULL || rgb == NULL || prev == NULL ? "out of memory"
                                                            : "the picture data does not unpack";
        free(idat);
        free(raw);
        free(rgb);
        free(prev);
        return NULL;
    }
    free(idat);
    for (y = 0; y < (int)h; y++) {
        int filter = raw[(size_t)y * (stride + 1)];

        row = raw + (size_t)y * (stride + 1) + 1;
        for (x = 0; x < stride; x++) {
            int a = x >= bpp ? row[x - bpp] : 0, b = prev[x], cc = x >= bpp ? prev[x - bpp] : 0;

            switch (filter) {
            case 1: row[x] = (u8)(row[x] + a); break;
            case 2: row[x] = (u8)(row[x] + b); break;
            case 3: row[x] = (u8)(row[x] + (a + b) / 2); break;
            case 4: row[x] = (u8)(row[x] + paeth(a, b, cc)); break;
            default: break;
            }
        }
        for (x = 0; x < (int)w; x++) {
            u8 *out = rgb + ((size_t)y * w + (u32)x) * 3;

            if (type == 3) {
                int bit = x * depth, v = (row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1);

                memcpy(out, palette + v * 3, 3);
            } else {
                int step = depth / 8;

                for (c = 0; c < 3; c++) {
                    /* grey fills all three; the high byte of 16 bits */
                    int ch = channels >= 3 ? c : 0;

                    out[c] = row[(x * channels + ch) * step];
                }
            }
        }
        memcpy(prev, row, (size_t)stride);
    }
    free(raw);
    free(prev);
    *width = (int)w;
    *height = (int)h;
    return rgb;
}

/* ---- writing ------------------------------------------------------------- */

static u32 crc_table[256];

static u32 crc(u32 c, const u8 *p, size_t n)
{
    size_t i;

    if (crc_table[1] == 0) {
        u32 k, v;
        int b;

        for (k = 0; k < 256; k++) {
            for (v = k, b = 0; b < 8; b++) {
                v = (v & 1) ? 0xedb88320u ^ (v >> 1) : v >> 1;
            }
            crc_table[k] = v;
        }
    }
    for (i = 0; i < n; i++) {
        c = crc_table[(c ^ p[i]) & 0xff] ^ (c >> 8);
    }
    return c;
}

static void put_be32(struct wbuf *b, u32 v)
{
    u8 p[4];

    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
    wb_bytes(b, p, 4);
}

static void chunk(struct wbuf *out, const char *kind, const u8 *data, u32 size)
{
    u32 c = crc(0xffffffffu, (const u8 *)kind, 4);

    put_be32(out, size);
    wb_bytes(out, kind, 4);
    wb_bytes(out, data, size);
    put_be32(out, crc(c, data, size) ^ 0xffffffffu);
}

void png_encode(struct wbuf *out, const u8 *rgb, int width, int height)
{
    static const u8 signature[8] = { 137, 'P', 'N', 'G', 13, 10, 26, 10 };
    u8 head[13];
    struct wbuf z;
    size_t row = (size_t)width * 3 + 1, total = row * (size_t)height, done = 0;
    u32 s1 = 1, s2 = 0;
    int y;
    u8 *raw = malloc(total);

    if (raw == NULL) {
        out->failed = 1;
        return;
    }
    for (y = 0; y < height; y++) {
        raw[(size_t)y * row] = 0;       /* no filter */
        memcpy(raw + (size_t)y * row + 1, rgb + (size_t)y * width * 3, (size_t)width * 3);
    }
    wb_init(&z);
    wb_u8(&z, 0x78);                    /* zlib head */
    wb_u8(&z, 0x01);
    while (done < total || total == 0) {
        size_t n = total - done < 65535 ? total - done : 65535;
        u8 block[5];

        block[0] = done + n == total ? 1 : 0;
        block[1] = (u8)n;
        block[2] = (u8)(n >> 8);
        block[3] = (u8)~n;
        block[4] = (u8)(~n >> 8);
        wb_bytes(&z, block, 5);
        wb_bytes(&z, raw + done, n);
        done += n;
        if (total == 0) {
            break;
        }
    }
    for (done = 0; done < total; done++) {
        s1 = (s1 + raw[done]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    put_be32(&z, s2 << 16 | s1);
    free(raw);

    wb_bytes(out, signature, 8);
    head[0] = (u8)(width >> 24);
    head[1] = (u8)(width >> 16);
    head[2] = (u8)(width >> 8);
    head[3] = (u8)width;
    head[4] = (u8)(height >> 24);
    head[5] = (u8)(height >> 16);
    head[6] = (u8)(height >> 8);
    head[7] = (u8)height;
    head[8] = 8;                        /* bits a channel */
    head[9] = 2;                        /* RGB */
    head[10] = head[11] = head[12] = 0;
    chunk(out, "IHDR", head, 13);
    chunk(out, "IDAT", z.data, (u32)z.size);
    chunk(out, "IEND", NULL, 0);
    if (z.failed) {
        out->failed = 1;
    }
    wb_free(&z);
}
