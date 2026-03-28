#include "image_proc.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

static inline uint8_t rgb_to_gray(uint8_t r, uint8_t g, uint8_t b) {
    return (uint8_t)((77 * r + 150 * g + 29 * b) >> 8);
}

bool ip_init(Image_Proc_Buffer *buf, int width, int height) {
    if (!buf || width <= 0 || height <= 0) {
        return false;
    }

    memset(buf, 0, sizeof(*buf));

    buf->width = width;
    buf->height = height;

    size_t count = (size_t)width * (size_t)height;

    buf->gray  = (uint8_t *)malloc(count);
    buf->blur  = (uint8_t *)malloc(count);
    buf->edges = (uint8_t *)malloc(count);
    buf->rgba  = (uint32_t *)malloc(count * sizeof(uint32_t));

    if (!buf->gray || !buf->blur || !buf->edges || !buf->rgba) {
        ip_destroy(buf);
        return false;
    }

    memset(buf->gray, 0, count);
    memset(buf->blur, 0, count);
    memset(buf->edges, 0, count);
    memset(buf->rgba, 0, count * sizeof(uint32_t));

    buf->target.valid = false;

    return true;
}

void ip_destroy(Image_Proc_Buffer *buf) {
    if (!buf) return;

    free(buf->gray);
    free(buf->blur);
    free(buf->edges);
    free(buf->rgba);

    memset(buf, 0, sizeof(*buf));
}

static void convert_to_grayscale(Image_Proc_Buffer *buf, const SDL_Surface *frame) {
    const uint8_t *pixels = (const uint8_t *)frame->pixels;
    const int pitch = frame->pitch;
    const int width = buf->width;
    const int height = buf->height;

    for (int y = 0; y < height; y++) {
        const uint8_t *row = pixels + y * pitch;
        for (int x = 0; x < width; x++) {
            const uint8_t *p = row + x * 3;
            buf->gray[y * width + x] = rgb_to_gray(p[0], p[1], p[2]);
        }
    }
}

static void apply_box_blur_3x3(Image_Proc_Buffer *buf) {
    const int w = buf->width;
    const int h = buf->height;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1) {
                buf->blur[y * w + x] = buf->gray[y * w + x];
                continue;
            }

            int sum = 0;
            for (int ky = -1; ky <= 1; ky++) {
                for (int kx = -1; kx <= 1; kx++) {
                    sum += buf->gray[(y + ky) * w + (x + kx)];
                }
            }

            buf->blur[y * w + x] = (uint8_t)(sum / 9);
        }
    }
}

static void apply_sobel_and_threshold(Image_Proc_Buffer *buf) {
    const int w = buf->width;
    const int h = buf->height;
    const int threshold = 80;

    memset(buf->edges, 0, (size_t)w * (size_t)h);

    for (int y = 1; y < h - 1; y++) {
        for (int x = 1; x < w - 1; x++) {
            int p00 = buf->blur[(y - 1) * w + (x - 1)];
            int p01 = buf->blur[(y - 1) * w + (x    )];
            int p02 = buf->blur[(y - 1) * w + (x + 1)];
            int p10 = buf->blur[(y    ) * w + (x - 1)];
            int p12 = buf->blur[(y    ) * w + (x + 1)];
            int p20 = buf->blur[(y + 1) * w + (x - 1)];
            int p21 = buf->blur[(y + 1) * w + (x    )];
            int p22 = buf->blur[(y + 1) * w + (x + 1)];

            int gx =
                -p00 + p02 +
                -2 * p10 + 2 * p12 +
                -p20 + p22;

            int gy =
                -p00 - 2 * p01 - p02 +
                 p20 + 2 * p21 + p22;

            int mag = (int)sqrt((double)(gx * gx + gy * gy));
            if (mag > 255) mag = 255;

            buf->edges[y * w + x] = (mag >= threshold) ? 255 : 0;
        }
    }
}

static void find_target_box(Image_Proc_Buffer *buf) {
    const int w = buf->width;
    const int h = buf->height;

    int min_x = w;
    int min_y = h;
    int max_x = -1;
    int max_y = -1;
    int count = 0;

    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (buf->edges[y * w + x] > 0) {
                count++;
                if (x < min_x) min_x = x;
                if (y < min_y) min_y = y;
                if (x > max_x) max_x = x;
                if (y > max_y) max_y = y;
            }
        }
    }

    if (count < 200 || max_x <= min_x || max_y <= min_y) {
        buf->target.valid = false;
        return;
    }

    int pad = 8;
    min_x -= pad;
    min_y -= pad;
    max_x += pad;
    max_y += pad;

    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x >= w) max_x = w - 1;
    if (max_y >= h) max_y = h - 1;

    buf->target.x = min_x;
    buf->target.y = min_y;
    buf->target.w = max_x - min_x + 1;
    buf->target.h = max_y - min_y + 1;
    buf->target.valid = true;
}

static void build_rgba_output(Image_Proc_Buffer *buf) {
    const int count = buf->width * buf->height;

    for (int i = 0; i < count; i++) {
        uint8_t v = buf->edges[i];
        buf->rgba[i] =
            (0xFFu << 24) |
            ((uint32_t)v << 16) |
            ((uint32_t)v << 8)  |
            (uint32_t)v;
    }
}

bool ip_process_frame(Image_Proc_Buffer *buf, const SDL_Surface *frame) {
    if (!buf || !frame || !frame->pixels) {
        return false;
    }

    if (frame->w != buf->width || frame->h != buf->height) {
        return false;
    }

    convert_to_grayscale(buf, frame);
    apply_box_blur_3x3(buf);
    apply_sobel_and_threshold(buf);
    find_target_box(buf);
    build_rgba_output(buf);

    return true;
}