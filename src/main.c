#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_camera.h>
#include <stdbool.h>
#include <stdio.h>

#include "image_proc.h"

static bool ensure_texture(SDL_Renderer *renderer,
                           SDL_Texture **tex,
                           int *tw,
                           int *th,
                           SDL_PixelFormat format,
                           int w,
                           int h)
{
    if (*tex && *tw == w && *th == h) {
        return true;
    }

    if (*tex) {
        SDL_DestroyTexture(*tex);
        *tex = NULL;
    }

    *tex = SDL_CreateTexture(renderer, format, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!*tex) {
        printf("Erro ao criar textura: %s\n", SDL_GetError());
        return false;
    }

    *tw = w;
    *th = h;
    return true;
}

static SDL_FRect get_fit_rect(SDL_Renderer *renderer, int tex_w, int tex_h) {
    int ww = 0;
    int wh = 0;
    SDL_GetRenderOutputSize(renderer, &ww, &wh);

    float scale_x = (float)ww / (float)tex_w;
    float scale_y = (float)wh / (float)tex_h;
    float scale = (scale_x < scale_y) ? scale_x : scale_y;

    float draw_w = tex_w * scale;
    float draw_h = tex_h * scale;
    float draw_x = ((float)ww - draw_w) * 0.5f;
    float draw_y = ((float)wh - draw_h) * 0.5f;

    SDL_FRect dst = { draw_x, draw_y, draw_w, draw_h };
    return dst;
}

static void draw_target_box(SDL_Renderer *renderer,
                            const SDL_FRect *video_rect,
                            int src_w,
                            int src_h,
                            const Target_Box *box)
{
    if (!box || !box->valid) {
        return;
    }

    float sx = video_rect->w / (float)src_w;
    float sy = video_rect->h / (float)src_h;

    SDL_FRect rect = {
        video_rect->x + box->x * sx,
        video_rect->y + box->y * sy,
        box->w * sx,
        box->h * sy
    };

    SDL_SetRenderDrawColor(renderer, 255, 0, 0, 255);
    SDL_RenderRect(renderer, &rect);
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_CAMERA)) {
        printf("Erro em SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window *cam_window = SDL_CreateWindow(
        "Webcam - ESC para sair",
        960, 720,
        SDL_WINDOW_RESIZABLE
    );

    SDL_Window *edge_window = SDL_CreateWindow(
        "Contornos",
        960, 720,
        SDL_WINDOW_RESIZABLE
    );

    if (!cam_window || !edge_window) {
        printf("Erro ao criar janelas: %s\n", SDL_GetError());
        if (cam_window) SDL_DestroyWindow(cam_window);
        if (edge_window) SDL_DestroyWindow(edge_window);
        SDL_Quit();
        return 1;
    }

    SDL_Renderer *cam_renderer = SDL_CreateRenderer(cam_window, NULL);
    SDL_Renderer *edge_renderer = SDL_CreateRenderer(edge_window, NULL);

    if (!cam_renderer || !edge_renderer) {
        printf("Erro ao criar renderers: %s\n", SDL_GetError());
        if (cam_renderer) SDL_DestroyRenderer(cam_renderer);
        if (edge_renderer) SDL_DestroyRenderer(edge_renderer);
        SDL_DestroyWindow(cam_window);
        SDL_DestroyWindow(edge_window);
        SDL_Quit();
        return 1;
    }

    int camera_count = 0;
    SDL_CameraID *cameras = SDL_GetCameras(&camera_count);
    if (!cameras || camera_count <= 0) {
        printf("Nenhuma camera encontrada.\n");
        SDL_DestroyRenderer(cam_renderer);
        SDL_DestroyRenderer(edge_renderer);
        SDL_DestroyWindow(cam_window);
        SDL_DestroyWindow(edge_window);
        SDL_Quit();
        return 1;
    }

    SDL_CameraSpec spec = {0};
    spec.width = 640;
    spec.height = 480;
    spec.framerate_numerator = 30;
    spec.framerate_denominator = 1;
    spec.format = SDL_PIXELFORMAT_RGB24;

    SDL_Camera *camera = SDL_OpenCamera(cameras[0], &spec);
    SDL_free(cameras);

    if (!camera) {
        printf("Erro ao abrir camera: %s\n", SDL_GetError());
        SDL_DestroyRenderer(cam_renderer);
        SDL_DestroyRenderer(edge_renderer);
        SDL_DestroyWindow(cam_window);
        SDL_DestroyWindow(edge_window);
        SDL_Quit();
        return 1;
    }

    SDL_Texture *cam_texture = NULL;
    SDL_Texture *edge_texture = NULL;
    int cam_tex_w = 0, cam_tex_h = 0;
    int edge_tex_w = 0, edge_tex_h = 0;

    Image_Proc_Buffer proc = {0};
    bool proc_ready = false;
    bool have_frame = false;
    bool have_edges = false;

    bool running = true;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                running = false;
            }

            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) {
                running = false;
            }
        }

        Uint64 timestamp_ns = 0;
        SDL_Surface *frame = SDL_AcquireCameraFrame(camera, &timestamp_ns);

        if (frame) {
            if (!ensure_texture(cam_renderer, &cam_texture, &cam_tex_w, &cam_tex_h,
                                frame->format, frame->w, frame->h)) {
                SDL_ReleaseCameraFrame(camera, frame);
                break;
            }

            if (!SDL_UpdateTexture(cam_texture, NULL, frame->pixels, frame->pitch)) {
                printf("Erro ao atualizar textura da camera: %s\n", SDL_GetError());
            } else {
                have_frame = true;
            }

            if (!proc_ready) {
                if (!ip_init(&proc, frame->w, frame->h)) {
                    printf("Erro ao iniciar buffers de processamento.\n");
                    SDL_ReleaseCameraFrame(camera, frame);
                    break;
                }
                proc_ready = true;
            }

            if (proc_ready && ip_process_frame(&proc, frame)) {
                if (!ensure_texture(edge_renderer, &edge_texture, &edge_tex_w, &edge_tex_h,
                                    SDL_PIXELFORMAT_ARGB8888, proc.width, proc.height)) {
                    SDL_ReleaseCameraFrame(camera, frame);
                    break;
                }

                if (!SDL_UpdateTexture(edge_texture, NULL, proc.rgba, proc.width * (int)sizeof(uint32_t))) {
                    printf("Erro ao atualizar textura dos contornos: %s\n", SDL_GetError());
                } else {
                    have_edges = true;
                }
            }

            SDL_ReleaseCameraFrame(camera, frame);
        }

        SDL_SetRenderDrawColor(cam_renderer, 20, 20, 20, 255);
        SDL_RenderClear(cam_renderer);
        if (have_frame && cam_texture) {
            SDL_FRect video_rect = get_fit_rect(cam_renderer, cam_tex_w, cam_tex_h);
            SDL_RenderTexture(cam_renderer, cam_texture, NULL, &video_rect);
            draw_target_box(cam_renderer, &video_rect, cam_tex_w, cam_tex_h, &proc.target);
        }
        SDL_RenderPresent(cam_renderer);

        SDL_SetRenderDrawColor(edge_renderer, 0, 0, 0, 255);
        SDL_RenderClear(edge_renderer);
        if (have_edges && edge_texture) {
            SDL_FRect edge_rect = get_fit_rect(edge_renderer, edge_tex_w, edge_tex_h);
            SDL_RenderTexture(edge_renderer, edge_texture, NULL, &edge_rect);
        }
        SDL_RenderPresent(edge_renderer);

        SDL_Delay(8);
    }

    if (cam_texture) SDL_DestroyTexture(cam_texture);
    if (edge_texture) SDL_DestroyTexture(edge_texture);

    ip_destroy(&proc);

    SDL_CloseCamera(camera);
    SDL_DestroyRenderer(cam_renderer);
    SDL_DestroyRenderer(edge_renderer);
    SDL_DestroyWindow(cam_window);
    SDL_DestroyWindow(edge_window);
    SDL_Quit();

    return 0;
}