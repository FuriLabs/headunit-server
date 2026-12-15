/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "preview.h"

#include <SDL.h>

struct preview {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int width;
    int height;
    gboolean pressed;
    gboolean exposed;
};

static uint32_t
android_keycode(SDL_Keycode key)
{
    switch (key) {
    case SDLK_HOME:
        return 3;
    case SDLK_ESCAPE:
    case SDLK_BACKSPACE:
        return 4;
    case SDLK_UP:
        return 19;
    case SDLK_DOWN:
        return 20;
    case SDLK_LEFT:
        return 21;
    case SDLK_RIGHT:
        return 22;
    case SDLK_SPACE:
        return 62;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return 66;
    default:
        return 0;
    }
}

Preview *
preview_new(int width, int height)
{
    SDL_setenv("SDL_VIDEODRIVER", "wayland", 0);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        g_warning("could not initialize SDL: %s", SDL_GetError());
        return NULL;
    }

    Preview *preview = g_new0(Preview, 1);
    preview->width = width;
    preview->height = height;
    preview->window = SDL_CreateWindow("Headunit preview", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, width, height,
                                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!preview->window)
        goto fail;

    preview->renderer = SDL_CreateRenderer(preview->window, -1, SDL_RENDERER_ACCELERATED);
    if (!preview->renderer)
        preview->renderer = SDL_CreateRenderer(preview->window, -1, SDL_RENDERER_SOFTWARE);
    if (!preview->renderer)
        goto fail;
    if (SDL_RenderSetLogicalSize(preview->renderer, preview->width, preview->height) != 0)
        goto fail;

    g_message("preview opened at %dx%d using SDL %s", width, height, SDL_GetCurrentVideoDriver());
    return preview;

fail:
    g_warning("could not create preview: %s", SDL_GetError());
    preview_free(preview);
    return NULL;
}

void
preview_free(Preview *preview)
{
    if (!preview)
        return;

    if (preview->texture)
        SDL_DestroyTexture(preview->texture);
    if (preview->renderer)
        SDL_DestroyRenderer(preview->renderer);
    if (preview->window)
        SDL_DestroyWindow(preview->window);
    SDL_Quit();
    g_free(preview);
}

static void
send_touch(Preview *preview, Shell *shell, headunit_touch_action action, int x, int y)
{
    shell_touch(shell, action, x * SHELL_WIDTH / preview->width,
                y * SHELL_HEIGHT / preview->height);
}

gboolean
preview_poll(Preview *preview, Shell *shell)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            return FALSE;
        case SDL_RENDER_DEVICE_RESET:
            SDL_DestroyTexture(preview->texture);
            preview->texture = NULL;
            break;
        case SDL_WINDOWEVENT:
            preview->exposed = TRUE;
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST && preview->pressed) {
                preview->pressed = FALSE;
                shell_touch(shell, HEADUNIT_TOUCH_UP, -1, -1);
            }
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (event.button.button == SDL_BUTTON_LEFT) {
                gboolean down = event.type == SDL_MOUSEBUTTONDOWN;
                if (down || preview->pressed) {
                    preview->pressed = down;
                    send_touch(preview, shell, down ? HEADUNIT_TOUCH_DOWN : HEADUNIT_TOUCH_UP,
                               event.button.x, event.button.y);
                }
            }
            break;
        case SDL_MOUSEWHEEL:
            shell_scroll(shell, event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ?
                         event.wheel.y : -event.wheel.y);
            break;
        case SDL_MOUSEMOTION:
            if (preview->pressed)
                send_touch(preview, shell, HEADUNIT_TOUCH_MOVE, event.motion.x, event.motion.y);
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP: {
            uint32_t keycode = android_keycode(event.key.keysym.sym);
            if (keycode && !event.key.repeat)
                shell_key(shell, keycode, event.type == SDL_KEYDOWN);
            break;
        }
        }
    }
    return TRUE;
}

gboolean
preview_draw(Preview *preview, cairo_surface_t *surface, const cairo_region_t *damage)
{
    int width = cairo_image_surface_get_width(surface);
    int height = cairo_image_surface_get_height(surface);

    if (!preview->texture || preview->width != width || preview->height != height) {
        if (preview->texture)
            SDL_DestroyTexture(preview->texture);
        preview->texture = SDL_CreateTexture(preview->renderer, SDL_PIXELFORMAT_RGB888,
                                             SDL_TEXTUREACCESS_STREAMING, width, height);
        if (!preview->texture)
            goto fail;
        if (SDL_RenderSetLogicalSize(preview->renderer, width, height) != 0)
            goto fail;
        preview->width = width;
        preview->height = height;
        damage = NULL;
    }

    if (!preview->exposed && damage && cairo_region_is_empty(damage))
        return TRUE;

    preview->exposed = FALSE;
    cairo_surface_flush(surface);
    int stride = cairo_image_surface_get_stride(surface);
    const uint8_t *pixels = cairo_image_surface_get_data(surface);
    int count = damage ? cairo_region_num_rectangles(damage) : 1;

    for (int i = 0; i < count; i++) {
        cairo_rectangle_int_t rect = { 0, 0, width, height };
        if (damage)
            cairo_region_get_rectangle(damage, i, &rect);

        SDL_Rect area = { rect.x, rect.y, rect.width, rect.height };
        if (SDL_UpdateTexture(preview->texture, &area, pixels + rect.y * stride + rect.x * 4, stride) != 0)
            goto fail;
    }

    SDL_SetRenderDrawColor(preview->renderer, 0, 0, 0, 255);
    if (SDL_RenderClear(preview->renderer) != 0 ||
        SDL_RenderCopy(preview->renderer, preview->texture, NULL, NULL) != 0)
        goto fail;
    SDL_RenderPresent(preview->renderer);
    return TRUE;

fail:
    g_warning("could not display preview: %s", SDL_GetError());
    return FALSE;
}
