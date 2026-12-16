/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "animation.h"
#include "widgets.h"

static double
progress(gint64 now, gint64 start, int milliseconds)
{
    if (!start)
        return 1;

    double remaining = 1 - CLAMP((now - start) / (milliseconds * 1000.0), 0.0, 1.0);
    return 1 - remaining * remaining * remaining;
}

static void
scale_at(cairo_t *cr, double x, double y, double scale)
{
    cairo_translate(cr, x, y);
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -x, -y);
}

static double
overlay_position(const Motion *motion, gint64 now)
{
    double t = progress(now, motion->list_start, 200);
    return motion->list_from + (motion->list_open - motion->list_from) * t;
}

static void
update_motion(Motion *motion, const shell_state *state, cairo_surface_t *surface, gint64 now)
{
    int width = cairo_image_surface_get_width(surface);
    int height = cairo_image_surface_get_height(surface);
    if (motion->frame && (width != cairo_image_surface_get_width(motion->frame) ||
                          height != cairo_image_surface_get_height(motion->frame) ||
                          motion->hidden != state->hidden)) {
        g_clear_pointer(&motion->frame, cairo_surface_destroy);
        g_clear_pointer(&motion->outgoing, cairo_surface_destroy);
        motion->page_start = 0;
    }

    guint day = state->page == PAGE_CALENDAR ? g_date_get_julian(&state->date) : 0;
    if (state->list_hidden != motion->list_hidden) {
        motion->expand_from = motion->expansion;
        motion->expand_start = now;
    }

    double expand = progress(now, motion->expand_start, 240);
    motion->expansion = motion->expand_from + (state->list_hidden - motion->expand_from) * expand;

    gboolean page = motion->page != state->page || motion->light != state->light ||
                    (state->page == PAGE_MEDIA && strcmp(motion->track, state->info.title)) ||
                    (day && (day != motion->day || motion->event_offset != state->event_offset));
    if (page && motion->frame) {
        g_clear_pointer(&motion->outgoing, cairo_surface_destroy);
        motion->outgoing = g_steal_pointer(&motion->frame);
        motion->from = motion->page;
        motion->page_start = now;
    }

    if (!motion->frame)
        motion->frame = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);

    if (progress(now, motion->page_start, 260) >= 1)
        g_clear_pointer(&motion->outgoing, cairo_surface_destroy);

    if (memcmp(motion->recent, state->recent, sizeof motion->recent)) {
        memcpy(motion->previous, motion->recent, sizeof motion->previous);
        motion->dock_start = motion->recent[0] ? now : 0;
        memcpy(motion->recent, state->recent, sizeof motion->recent);
    }

    if (state->list_open != motion->list_open) {
        motion->list_from = overlay_position(motion, now);
        motion->list_start = now;
        motion->list_open = state->list_open;
    }

    gboolean changed = state->note.count != motion->rows.count;
    for (guint i = 0; i < state->note.count; i++) {
        if (state->note.items[i].serial != motion->rows.items[i].serial)
            changed = TRUE;
    }

    if (changed) {
        motion->old_rows = motion->rows;
        motion->rows = state->note;
        motion->rows_start = now;
    }

    NotificationItem banner = { 0 };
    if (banner_visible(state))
        banner = state->note.current;

    if (banner.serial != motion->banner.serial) {
        motion->leaving = motion->banner;
        motion->banner = banner;
        motion->banner_start = now;
    }

    if (page || motion->pressed != state->pressed) {
        motion->pressed = state->pressed;
        motion->press_start = now;
    }

    if (state->page == PAGE_MEDIA)
        g_strlcpy(motion->track, state->info.title, sizeof motion->track);

    motion->day = day;
    motion->event_offset = state->event_offset;
    motion->page = state->page;
    motion->light = state->light;
    motion->hidden = state->hidden;
    motion->list_hidden = state->list_hidden;
}

static void
paint_layer(cairo_t *cr, double opacity)
{
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, opacity);
}

static void
animate_banner(cairo_t *cr, const shell_state *state, const NotificationItem *item,
               double offset, double opacity)
{
    if (!item->serial || opacity <= 0)
        return;

    cairo_save(cr);
    cairo_translate(cr, state->right_hand ? 504 : 0, offset);
    cairo_rectangle(cr, 44, 32, 690, 160);
    cairo_clip(cr);
    if (opacity < 1)
        cairo_push_group(cr);

    draw_banner(cr, state, item);
    if (opacity < 1)
        paint_layer(cr, opacity);

    cairo_restore(cr);
}

static void
animated_button(cairo_t *cr, const shell_state *state, const Motion *motion, int index, gint64 now)
{
    const shell_button *b = get_button(state->page, index);
    cairo_save(cr);
    if (index > 0 && index <= (int)G_N_ELEMENTS(state->recent) &&
        motion->previous[index - 1] != state->recent[index - 1]) {
        double t = progress(now, motion->dock_start, 190);
        scale_at(cr, b->x + b->w / 2, b->y + b->h / 2, 0.72 + 0.28 * t);
        cairo_translate(cr, 0, 10 * (1 - t));
    }

    if (state->page == PAGE_HOME && index >= FIRST_ROW)
        cairo_translate(cr, 0, 248 * (motion->expansion - state->list_hidden));

    if (index == state->pressed) {
        int y = b->y + b->h / 2;
        if (state->page == PAGE_HOME && state->list_hidden && index >= FIRST_ROW)
            y += 248;

        scale_at(cr, b->x + b->w / 2, y, 1 - 0.08 * progress(now, motion->press_start, 90));
    }

    draw_button(cr, state, index);
    cairo_restore(cr);
}

static void
clip_damage(cairo_t *cr, const cairo_region_t *region)
{
    int count = cairo_region_num_rectangles(region);
    for (int i = 0; i < count; i++) {
        cairo_rectangle_int_t rect;
        cairo_region_get_rectangle(region, i, &rect);
        cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
    }

    cairo_clip(cr);
}

static void
render_background(Shell *shell, shell_state *state, gint64 now, double sx, double sy, double rows)
{
    Motion *motion = &shell->motion;
    double t = progress(now, motion->page_start, 260);
    double remaining = 1 - t;
    gboolean map = (motion->from == PAGE_HOME && state->page == PAGE_NAVIGATION) ||
                   (motion->from == PAGE_NAVIGATION && state->page == PAGE_HOME);
    cairo_t *cr = cairo_create(motion->frame);
    clip_damage(cr, shell->damage.page);
    cairo_scale(cr, sx, sy);
    set_color(cr, state->light ? LIGHT_BG : COLOR_BG);
    cairo_paint(cr);
    if (state->wallpaper) {
        cairo_save(cr);
        if (state->page == PAGE_HOME || state->page == PAGE_NAVIGATION) {
            cairo_rectangle(cr, 0, DASHBOARD_HEIGHT, SHELL_WIDTH, SHELL_HEIGHT - DASHBOARD_HEIGHT);
            cairo_clip(cr);
        }

        cairo_scale(cr, SHELL_WIDTH / 1920.0, SHELL_HEIGHT / 1080.0);
        cairo_set_source_surface(cr, state->wallpaper, 0, 0);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
        cairo_paint_with_alpha(cr, state->light ? 0.56 : 0.64);
        cairo_restore(cr);
    }

    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, SHELL_WIDTH, 634);
    cairo_clip(cr);

    if (map && t < 1) {
        double shift = SIDEBAR_WIDTH * (state->page == PAGE_HOME ? remaining : t);
        state->page = PAGE_HOME;
        render_page(cr, state, motion, rows, shift);
        for (int i = FIRST_ROW; i < button_count(PAGE_HOME); i++)
            animated_button(cr, state, motion, i, now);

        state->page = motion->page;
    } else {
        if (state->page == PAGE_DRAWER) {
            cairo_translate(cr, 0, remaining * 85);
            scale_at(cr, 640, 320, 1 - remaining * 0.09);
        } else if (motion->from != state->page) {
            cairo_translate(cr, 0, remaining * 26);
            scale_at(cr, 640, 320, 1 - remaining * 0.035);
        }

        render_page(cr, state, motion, rows, 0);

        for (int i = FIRST_ROW; i < button_count(state->page); i++) {
            cairo_save(cr);
            if (state->page == PAGE_DRAWER && t < 1) {
                const shell_button *b = get_button(state->page, i);
                double delay = (i - FIRST_ROW) * 5500;
                double p = progress(now, motion->page_start + (gint64)delay, 220);
                scale_at(cr, b->x + b->w / 2, b->y + b->h / 2, 0.8 + 0.2 * p);
            }

            animated_button(cr, state, motion, i, now);
            cairo_restore(cr);
        }
    }

    cairo_restore(cr);
    if (motion->outgoing && !map) {
        cairo_save(cr);
        cairo_rectangle(cr, 0, 0, SHELL_WIDTH, 634);
        cairo_clip(cr);

        if (motion->from == PAGE_DRAWER) {
            cairo_translate(cr, 0, t * 90);
            scale_at(cr, 640, 320, 1 - t * 0.08);
        } else if (motion->from != state->page) {
            cairo_translate(cr, 0, -24 * t);
        }

        cairo_scale(cr, 1 / sx, 1 / sy);
        cairo_set_source_surface(cr, motion->outgoing, 0, 0);
        cairo_paint_with_alpha(cr, remaining);
        cairo_restore(cr);
    }

    cairo_destroy(cr);
}

void
animation_render(Shell *shell, shell_state *state, cairo_surface_t *surface)
{
    Motion *motion = &shell->motion;
    gint64 now = g_get_monotonic_time();
    update_motion(motion, state, surface, now);
    double sx = cairo_image_surface_get_width(surface) / (double)SHELL_WIDTH;
    double sy = cairo_image_surface_get_height(surface) / (double)SHELL_HEIGHT;
    double rows = progress(now, motion->rows_start, 180);
    damage_update(shell, state, surface, now);
    if (cairo_region_is_empty(shell->damage.output))
        return;

    if (!cairo_region_is_empty(shell->damage.page))
        render_background(shell, state, now, sx, sy, rows);

    cairo_t *cr = cairo_create(surface);
    clip_damage(cr, shell->damage.output);
    cairo_set_source_surface(cr, motion->frame, 0, 0);
    cairo_paint(cr);
    cairo_scale(cr, sx, sy);

    double left, top, right, bottom;
    cairo_clip_extents(cr, &left, &top, &right, &bottom);
    if (bottom > 636) {
        for (int i = 0; i < FIRST_ROW; i++) {
            const shell_button *button = get_button(state->page, i);
            if (button->x - 6 < right && button->x + button->w + 6 > left)
                animated_button(cr, state, motion, i, now);
        }
    }

    double overlay = overlay_position(motion, now);
    if (overlay > 0 && top < 634) {
        cairo_save(cr);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.38 * overlay);
        cairo_rectangle(cr, 0, 0, SHELL_WIDTH, 634);
        cairo_clip(cr);
        cairo_paint(cr);
        cairo_translate(cr, state->right_hand ? -848 : 0, (1 - overlay) * 42);
        scale_at(cr, 1080, 624, 0.92 + 0.08 * overlay);
        cairo_rectangle(cr, 864, 392, 400, 232);
        cairo_clip(cr);

        if (overlay < 1)
            cairo_push_group(cr);

        draw_notification_list(cr, state, motion, rows);
        if (overlay < 1)
            paint_layer(cr, overlay);

        cairo_restore(cr);
    }

    double enter = progress(now, motion->banner_start, 230);
    double leave = progress(now, motion->banner_start, 155);
    if (motion->banner.serial && state->banner_y != (int)(38 + (enter - 1) * 76)) {
        g_mutex_lock(&shell->lock);
        shell->state.banner_y = 38 + (enter - 1) * 76;
        g_mutex_unlock(&shell->lock);
    }

    animate_banner(cr, state, &motion->leaving, -62 * leave, 1 - leave);
    animate_banner(cr, state, &motion->banner, (enter - 1) * 76, enter);

    cairo_destroy(cr);
    cairo_surface_flush(surface);
}
