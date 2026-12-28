/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "daemon/preview.h"

#include <SDL.h>

struct preview {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    int width;
    int height;
    ShellTouches touches;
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
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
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

static gboolean
preview_viewport(Preview *preview, SDL_Rect *rect, int *width, int *height)
{
    if (SDL_GetRendererOutputSize(preview->renderer, width, height) != 0 ||
        *width <= 0 || *height <= 0 || preview->width <= 0 || preview->height <= 0)
        return FALSE;

    int w = *width, h = *height;
    if ((int64_t)w * preview->height > (int64_t)h * preview->width)
        w = MAX(1, (int)((int64_t)h * preview->width / preview->height));
    else
        h = MAX(1, (int)((int64_t)w * preview->height / preview->width));

    *rect = (SDL_Rect){ (*width - w) / 2, (*height - h) / 2, w, h };
    return TRUE;
}

static gboolean
preview_point(Preview *preview, double x, double y, int *sx, int *sy)
{
    SDL_Rect rect;
    int width, height;

    *sx = *sy = -1;
    if (!isfinite(x) || !isfinite(y) ||
        !preview_viewport(preview, &rect, &width, &height))
        return FALSE;

    /* x and y are fractions of the window */
    double px = x * width - rect.x;
    double py = y * height - rect.y;
    if (px < 0 || py < 0 || px >= rect.w || py >= rect.h)
        return FALSE;

    *sx = MIN(SHELL_WIDTH - 1, (int)(px * SHELL_WIDTH / rect.w));
    *sy = MIN(SHELL_HEIGHT - 1, (int)(py * SHELL_HEIGHT / rect.h));
    return TRUE;
}

static gboolean
mouse_point(Preview *preview, int x, int y, int *sx, int *sy)
{
    int width, height;
    SDL_GetWindowSize(preview->window, &width, &height);
    if (width <= 0 || height <= 0) {
        *sx = *sy = -1;
        return FALSE;
    }

    return preview_point(preview, (double)x / width, (double)y / height, sx, sy);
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
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST &&
                    (preview->pressed || preview->touches.count)) {
                    preview->touches = (ShellTouches){0};
                    preview->pressed = FALSE;
                    shell_touch(shell, HEADUNIT_TOUCH_UP, -1, -1);
                }

                break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP: {
                if (event.button.which == SDL_TOUCH_MOUSEID ||
                    event.button.button != SDL_BUTTON_LEFT || preview->touches.count)
                    break;

                gboolean down = event.type == SDL_MOUSEBUTTONDOWN;
                int x, y;

                gboolean inside = mouse_point(preview, event.button.x, event.button.y, &x, &y);
                if (down && inside && !preview->pressed) {
                    preview->pressed = TRUE;
                    shell_touch(shell, HEADUNIT_TOUCH_DOWN, x, y);
                } else if (!down && preview->pressed) {
                    preview->pressed = FALSE;
                    shell_touch(shell, HEADUNIT_TOUCH_UP, x, y);
                }

                break;
            }
            case SDL_FINGERDOWN:
            case SDL_FINGERMOTION:
            case SDL_FINGERUP: {
                if (event.tfinger.touchId == SDL_MOUSE_TOUCHID || preview->pressed)
                    break;

                int x, y;
                gboolean inside = preview_point(preview, event.tfinger.x, event.tfinger.y, &x, &y);
                if (!inside && event.type != SDL_FINGERUP)
                    break;

                shell_finger(shell, &preview->touches,
                             event.type == SDL_FINGERDOWN ? HEADUNIT_TOUCH_DOWN :
                             event.type == SDL_FINGERUP ? HEADUNIT_TOUCH_UP : HEADUNIT_TOUCH_MOVE,
                             event.tfinger.fingerId, x, y);
                break;
            }
            case SDL_MOUSEWHEEL:
                if (event.wheel.which != SDL_TOUCH_MOUSEID && !preview->touches.count)
                    shell_scroll(shell, event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ?
                                 event.wheel.y : -event.wheel.y);
                break;
            case SDL_MOUSEMOTION: {
                int x, y;
                if (event.motion.which != SDL_TOUCH_MOUSEID && preview->pressed &&
                    mouse_point(preview, event.motion.x, event.motion.y, &x, &y))
                    shell_touch(shell, HEADUNIT_TOUCH_MOVE, x, y);
                break;
            }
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

    SDL_Rect rect;
    int output_width, output_height;
    if (!preview_viewport(preview, &rect, &output_width, &output_height)) {
        preview->exposed = TRUE;
        return TRUE;
    }

    SDL_SetRenderDrawColor(preview->renderer, 0, 0, 0, 255);
    if (SDL_RenderClear(preview->renderer) != 0 ||
        SDL_RenderCopy(preview->renderer, preview->texture, NULL, &rect) != 0)
        goto fail;

    SDL_RenderPresent(preview->renderer);
    return TRUE;

fail:
    g_warning("could not display preview: %s", SDL_GetError());
    return FALSE;
}
