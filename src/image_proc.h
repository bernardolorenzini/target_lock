#ifndef IMAGE_PROC_H
#define IMAGE_PROC_H

#include <stdint.h>
#include <stdbool.h>
#include <SDL3/SDL.h>

typedef struct Target_Box {
    int x;
    int y;
    int w;
    int h;
    bool valid;
} Target_Box;

typedef struct Image_Proc_Buffer {
    int width;
    int height;

    uint8_t *gray;
    uint8_t *blur;
    uint8_t *edges;
    uint32_t *rgba;

    Target_Box target;
} Image_Proc_Buffer;

bool ip_init(Image_Proc_Buffer *buf, int width, int height);
void ip_destroy(Image_Proc_Buffer *buf);
bool ip_process_frame(Image_Proc_Buffer *buf, const SDL_Surface *frame);

#endif