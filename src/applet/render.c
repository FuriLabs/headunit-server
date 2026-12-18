/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "widgets.h"
#include "settings.h"

static void
draw_map(cairo_t *cr, const shell_state *state, int x, int y, int w, int h)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned accent = state->accent;
    double left, top, right, bottom;
    cairo_clip_extents(cr, &left, &top, &right, &bottom);
    if (left >= x + w || right <= x || top >= y + h || bottom <= y)
        return;

    int cx = x + w / 2;
    int cy = y + h / 2;

    cairo_save(cr);
    rounded_path(cr, x, y, w, h, 32);
    cairo_clip(cr);
    set_color(cr, state->light ? 0xdce9ea : 0x172830);
    cairo_paint(cr);
    cairo_translate(cr, cx, cy);
    cairo_rotate(cr, -0.32);
    rounded_rect(cr, -380, -240, 200, 150, 22, state->light ? 0xb7ddcc : 0x1c3a36);
    rounded_rect(cr, 100, 64, 270, 210, 22, state->light ? 0xb7ddcc : 0x1c3a36);
    set_color(cr, state->light ? 0xf5f9fa : 0x2b3c46);
    cairo_set_line_width(cr, 5);

    for (int i = -800; i <= 800; i += 80) {
        cairo_move_to(cr, i, -640);
        cairo_line_to(cr, i, 640);
        cairo_move_to(cr, -800, i);
        cairo_line_to(cr, 800, i);
    }

    cairo_stroke(cr);
    set_color(cr, state->light ? 0x91cee9 : 0x16455e);
    cairo_set_line_width(cr, 64);
    cairo_move_to(cr, 540, -650);
    cairo_curve_to(cr, 460, 80, -120, -320, -320, 650);
    cairo_stroke(cr);
    set_color(cr, state->light ? 0xffffff : 0x465662);
    cairo_set_line_width(cr, 14);
    cairo_move_to(cr, -800, -320);
    cairo_curve_to(cr, -30, -320, -320, 160, 180, 160);
    cairo_line_to(cr, 800, 160);
    cairo_move_to(cr, 160, -640);
    cairo_line_to(cr, 160, 640);
    cairo_stroke(cr);
    cairo_restore(cr);

    rounded_rect(cr, cx - 164, cy - 98, 328, 196, 36, card);
    set_color(cr, accent);
    cairo_move_to(cr, cx + 24, cy - 70);
    cairo_line_to(cr, cx + 4, cy - 16);
    cairo_line_to(cr, cx - 4, cy - 42);
    cairo_line_to(cr, cx - 30, cy - 50);
    cairo_close_path(cr);
    cairo_fill(cr);
    center_text(cr, cx, cy + 19, 31, fg, "Navigation");
    center_text(cr, cx, cy + 60, 20, dim, "Map not connected");
}

static void
media_label(cairo_t *cr, int x, int y, int size, unsigned color,
            const char *label, gboolean bold)
{
    cairo_save(cr);
    cairo_rectangle(cr, x, y - size, 1240 - x, size * 1.35);
    cairo_clip(cr);
    text(cr, x, y, size, color, label, bold);
    cairo_restore(cr);
}

static void
draw_cover(cairo_t *cr, cairo_surface_t *art, double x, double y, double size)
{
    int w = cairo_image_surface_get_width(art);
    int h = cairo_image_surface_get_height(art);
    double scale = size / MIN(w, h);

    cairo_save(cr);
    rounded_path(cr, x, y, size, size, size * 0.10);
    cairo_clip(cr);
    cairo_translate(cr, x + size / 2, y + size / 2);
    cairo_scale(cr, scale, scale);
    cairo_set_source_surface(cr, art, -w / 2.0, -h / 2.0);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_paint(cr);
    cairo_restore(cr);
}

void
draw_notification_list(cairo_t *cr, const shell_state *state, const Motion *motion, double rows)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->accent;

    if (state->page == PAGE_HOME)
        rounded_rect(cr, 1064 - SIDEBAR_WIDTH / 2, 384, SIDEBAR_WIDTH, DASHBOARD_HEIGHT - 384, 32, card);
    else
        rounded_rect(cr, 864, 392, 400, 232, 32, card);

    const NotificationInfo *notes = &state->note;
    text(cr, 888, 429, 22, accent, "Notifications", TRUE);
    if (notes->count)
        text(cr, 1180, 429, 20, accent, "Clear", TRUE);
    else
        text(cr, 888, 508, 24, dim, "No new notifications", FALSE);

    cairo_save(cr);
    cairo_rectangle(cr, 876, 440, 376, 176);
    cairo_clip(cr);
    guint leaving = rows < 1 ? motion->old_rows.count : 0;
    for (guint i = 0; i < notes->count + leaving; i++) {
        gboolean removed = i >= notes->count;
        const NotificationItem *item = removed ? &motion->old_rows.items[i - notes->count] : &notes->items[i];

        if (removed) {
            gboolean found = FALSE;

            for (guint j = 0; j < notes->count; j++) {
                if (item->serial == notes->items[j].serial)
                    found = TRUE;
            }

            if (found)
                continue;
        }

        cairo_save(cr);
        if (removed) {
            cairo_translate(cr, 96 * rows, 0);
            cairo_push_group(cr);
        }

        int y = 440 + 58 * i;
        int origin = y - 32;
        for (guint j = 0; j < motion->old_rows.count; j++) {
            if (item->serial == motion->old_rows.items[j].serial)
                origin = 440 + 58 * j;
        }

        y = removed ? origin : y + (int)((origin - y) * (1 - rows));
        gboolean active = i == notes->highlight;
        if (active)
            rounded_rect(cr, 876, y, 376, 56, 16, state->light ? LIGHT_BUTTON : COLOR_BUTTON);

        const char *app = *item->app ? item->app : "Notification";
        g_autofree char *heading = state->hidden || !*item->title ? g_strdup(app) :
                                   g_strdup_printf("%s  -  %s", app, item->title);
        cairo_save(cr);
        cairo_rectangle(cr, 888, y, 304, 56);
        cairo_clip(cr);
        media_label(cr, 890, y + 22, 18, active ? accent : fg, heading, TRUE);
        media_label(cr, 890, y + 45, 18, dim, state->hidden ? "Message hidden" : item->body, FALSE);
        cairo_restore(cr);

        cairo_save(cr);
        set_color(cr, dim);
        cairo_set_line_width(cr, 3);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_move_to(cr, 1217, y + 20);
        cairo_line_to(cr, 1233, y + 36);
        cairo_move_to(cr, 1233, y + 20);
        cairo_line_to(cr, 1217, y + 36);
        cairo_stroke(cr);
        cairo_restore(cr);

        if (removed) {
            cairo_pop_group_to_source(cr);
            cairo_paint_with_alpha(cr, 1 - rows);
        }

        cairo_restore(cr);
    }

    cairo_restore(cr);
}

static void
draw_progress(cairo_t *cr, const shell_state *state, double x, double y, double width)
{
    if (!state->info.has_progress)
        return;

    rounded_rect(cr, x, y, width, 6, 3, state->light ? LIGHT_BUTTON : COLOR_BUTTON);
    double filled = width * state->info.progress;
    if (filled > 0)
        rounded_rect(cr, x, y, filled, 6, MIN(3.0, filled / 2), state->accent);
}

static const char *
call_title(const CallInfo *call)
{
    if (!strcmp(call->state, "incoming"))
        return "Incoming call";
    if (!strcmp(call->state, "waiting"))
        return "Call waiting";
    if (!strcmp(call->state, "dialing"))
        return "Dialing...";
    if (!strcmp(call->state, "alerting"))
        return "Ringing...";
    if (!strcmp(call->state, "held"))
        return "On hold";

    return "In call";
}

static void
draw_home_call(cairo_t *cr, const shell_state *state, double expand)
{
    const CallInfo *call = &state->call;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    const char *name = *call->name ? call->name : call->number;
    text(cr, 888, 60, 24, state->accent, call_title(call), TRUE);

    double radius = 28 + 50 * expand;
    double x = 916 + 148 * expand;
    double y = 119 + 78 * expand;
    rounded_rect(cr, x - radius, y - radius, radius * 2, radius * 2, radius, state->accent);
    g_autofree char *initial = *call->name ? g_utf8_substring(call->name, 0, 1) : g_strdup("?");
    center_text(cr, x, y, radius, state->light ? LIGHT_CARD : COLOR_BG, initial);

    media_label(cr, 888, 192 + 212 * expand, 29, fg, name, TRUE);
    if (*call->error || call->busy || *call->name) {
        const char *detail = *call->error ? call->error : call->busy ? "Connecting..." : call->number;
        media_label(cr, 888, 233 + 219 * expand, 21, dim, detail, FALSE);
    }
}

static void
draw_home_music(cairo_t *cr, const shell_state *state, double expand)
{
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->accent;

    text(cr, 888, 60, 24, accent, "Music", TRUE);
    double reveal = MAX(0.0, 2 * expand - 1);
    int label_x = state->info.art ? 1012 - 124 * reveal : 888;

    if (state->info.art) {
        draw_cover(cr, state->info.art, 888 + 56 * reveal, 88, 108 + 132 * reveal);
    } else if (expand > 0) {
        cairo_save(cr);
        cairo_translate(cr, 1064, 84 + 122 * expand);
        cairo_scale(cr, expand, expand);
        rounded_rect(cr, -28, -40, 56, 12, 3, accent);

        for (int x = -28; x <= 20; x += 48) {
            rounded_rect(cr, x, -36, 8, 64, 4, accent);
            rounded_rect(cr, x - 22, 16, 30, 24, 12, accent);
        }

        cairo_restore(cr);
    }

    int size = state->info.art ? 26 + 4 * expand : 34 - 4 * expand;
    media_label(cr, label_x, 132 + 250 * expand, size, fg, state->info.title, TRUE);
    media_label(cr, label_x, 184 + 242 * expand, state->info.art ? 22 + 2 * expand : 26 - 2 * expand,
                accent, state->info.artist, FALSE);
    media_label(cr, 888, 226 + 246 * expand, 20, dim, state->info.status, FALSE);

    draw_progress(cr, state, 888, 244 + 248 * expand, 352);
}

static void
draw_sidebar(cairo_t *cr, const shell_state *state, const Motion *motion, double rows)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    double left, top, right, bottom;
    cairo_clip_extents(cr, &left, &top, &right, &bottom);
    double expand = motion->expansion;
    if (expand == 0 && top >= 384) {
        draw_notification_list(cr, state, motion, rows);
        return;
    }

    rounded_rect(cr, 1064 - SIDEBAR_WIDTH / 2, 0, SIDEBAR_WIDTH,
                 384 + (DASHBOARD_HEIGHT - 384) * expand, 32, card);
    if (*state->call.path)
        draw_home_call(cr, state, expand);
    else
        draw_home_music(cr, state, expand);

    if (expand < 1 && bottom > 384) {
        cairo_save(cr);
        cairo_rectangle(cr, 1064 - SIDEBAR_WIDTH / 2, 384, SIDEBAR_WIDTH, DASHBOARD_HEIGHT - 384);
        cairo_clip(cr);
        cairo_translate(cr, 0, (DASHBOARD_HEIGHT - 384) * expand);
        draw_notification_list(cr, state, motion, rows);
        cairo_restore(cr);
    }
}

static void
draw_media(cairo_t *cr, const shell_state *state)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned button = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->accent;

    rounded_rect(cr, 16, 16, 1248, 608, 32, card);
    text(cr, 64, 90, 38, fg, "Media", TRUE);
    rounded_rect(cr, 64, 160, 400, 400, 24, button);
    if (state->info.art)
        draw_cover(cr, state->info.art, 64, 160, 400);
    else
        center_text(cr, 264, 360, 38, accent, state->info.playing ? "Playing" : "Music");

    media_label(cr, 540, 226, 48, fg, state->info.title, TRUE);
    media_label(cr, 540, 286, 28, dim, state->info.artist, FALSE);
    media_label(cr, 540, 334, 24, dim, state->info.status, FALSE);
    draw_progress(cr, state, 540, 358, 580);
}

static void
draw_recent(cairo_t *cr, const shell_state *state, const CallDetails *details,
            int y, unsigned fg)
{
    gboolean missed = !strcmp(details->direction, "missed");
    gboolean rejected = !strcmp(details->direction, "rejected");
    gboolean cancelled = !strcmp(details->direction, "cancelled");
    gboolean outgoing = !strcmp(details->direction, "outgoing") || cancelled;
    const char *label = missed ? "Missed" : rejected ? "Rejected" : cancelled ? "Cancelled" :
                        outgoing ? "Outgoing" : "Incoming";
    unsigned color = missed ? (state->light ? 0xb32838 : 0xff9299) : fg;

    cairo_save(cr);
    cairo_translate(cr, 96, y + 46);
    if (!outgoing)
        cairo_rotate(cr, G_PI);

    set_color(cr, color);
    cairo_set_line_width(cr, 3);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, -10, 10);
    cairo_line_to(cr, 10, -10);
    cairo_line_to(cr, -5, -10);
    cairo_move_to(cr, 10, -10);
    cairo_line_to(cr, 10, 5);
    cairo_stroke(cr);
    cairo_restore(cr);

    text(cr, 132, y + 70, 19, color, label, FALSE);
    if (*details->date) {
        g_autofree char *time = format_clock(details->minute, state->clock_12h);
        text(cr, 788, y + 54, 21, fg, details->date, FALSE);
        text(cr, 1012, y + 54, 21, fg, time, FALSE);
    }
}

static void
draw_telephony(cairo_t *cr, const shell_state *state)
{
    const CallInfo *call = &state->call;
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->accent;
    const char *status = *call->error ? call->error : call->busy ? "Connecting..." : "";

    rounded_rect(cr, 16, 16, 1248, 608, 32, card);
    if (state->page == PAGE_TELEPHONY) {
        const ContactPage *page = &state->contacts;

        if (!page->total) {
            center_text(cr, 640, 348, 30, dim, page->status);
            return;
        }

        cairo_save(cr);
        cairo_rectangle(cr, 48, LIST_TOP, 1176, LIST_HEIGHT);
        cairo_clip(cr);

        for (int i = 0; i < CONTACT_PAGE_SIZE && page->offset + i < page->total; i++) {
            const Contact *contact = &page->rows[i];
            int row = (int)page->offset + i;
            int y = LIST_TOP + row * ROW_HEIGHT - state->scroll;
            if (y >= LIST_TOP + LIST_HEIGHT)
                break;

            int index = PHONE_ROW + row;
            gboolean pressed = state->pressed == index && *contact->number;
            unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
            unsigned ink = state->light ? LIGHT_CARD : COLOR_BG;

            if (state->focus == index)
                rounded_rect(cr, 48, y, 1176, 92, 22, accent);

            rounded_rect(cr, 51, y + 3, 1170, 86, 19, pressed ? accent : fill);
            cairo_save(cr);
            cairo_rectangle(cr, 82, y + 4, state->recents ? 682 : 1070, 84);
            cairo_clip(cr);
            text(cr, state->recents ? 132 : 82, y + (state->recents ? 39 : 55),
                 26, pressed ? ink : fg, contact->name, TRUE);
            cairo_restore(cr);

            if (state->recents)
                draw_recent(cr, state, &page->details[i], y, pressed ? ink : dim);

            if (!*contact->number)
                continue;

            set_color(cr, pressed ? ink : accent);
            cairo_set_line_width(cr, 3);
            cairo_move_to(cr, 1174, y + 36);
            cairo_line_to(cr, 1184, y + 46);
            cairo_line_to(cr, 1174, y + 56);
            cairo_stroke(cr);
        }

        cairo_restore(cr);

        int limit = scroll_limit(state);
        if (limit > 0) {
            int height = MAX(32, LIST_HEIGHT * LIST_HEIGHT / (limit + LIST_HEIGHT));
            double pos = (LIST_HEIGHT - height) * (double)state->scroll / limit;
            rounded_rect(cr, 1236, LIST_TOP + pos, 6, height, 3, accent);
        }

        return;
    }

    if (state->page == PAGE_CONFIRM) {
        center_text(cr, 640, 140, 26, accent, "Call contact");
        cairo_save(cr);
        cairo_rectangle(cr, 70, 198, 1140, 100);
        cairo_clip(cr);
        center_text(cr, 640, 248, 46, fg, state->selected.name);
        cairo_restore(cr);
        center_text(cr, 640, 354, 22, accent, status);
        return;
    }

    const char *title = call_title(call);
    center_text(cr, 640, 156, 32, accent, title);
    if (*call->name) {
        cairo_save(cr);
        cairo_rectangle(cr, 70, 185, 1140, 100);
        cairo_clip(cr);
        center_text(cr, 640, 234, 46, fg, call->name);
        cairo_restore(cr);
        center_text(cr, 640, 288, 25, dim, call->number);
    } else {
        center_text(cr, 640, 252, strlen(call->number) > 25 ? 32 : 56, fg, call->number);
    }

    center_text(cr, 640, 332, 24, dim, status);
}

static void
weather_label(cairo_t *cr, int x, int y, int width, int size, unsigned color,
              const char *value, gboolean bold)
{
    cairo_save(cr);
    cairo_rectangle(cr, x, y - size, width, size * 1.35);
    cairo_clip(cr);
    text(cr, x, y, size, color, value, bold);
    cairo_restore(cr);
}

static void
draw_weather(cairo_t *cr, const shell_state *state)
{
    const WeatherInfo *w = weather_get_info(state->weather);
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->accent;

    rounded_rect(cr, 16, 16, 1248, 608, 32, card);
    if (!*w->temperature) {
        weather_icon(cr, w->icon, 640, 205, 140, fg);
        center_text(cr, 640, 330, 40, fg, *w->city ? w->city : "Weather");
        center_text(cr, 640, 404, 26, dim, *w->status ? w->status :
                    "Allow location access or save a city in GNOME Weather");
        return;
    }

    weather_label(cr, 64, 95, 636, 40, fg, w->city, TRUE);
    g_autoptr(GDateTime) when = w->updated ? g_date_time_new_from_unix_local(w->updated) : NULL;
    const char *location = w->saved ? "Saved location" : "Current location";
    char subtitle[128];
    if (when) {
        int minutes = g_date_time_get_hour(when) * 60 + g_date_time_get_minute(when);
        g_autofree char *day = g_date_time_format(when, "%a");
        g_autofree char *updated = format_clock(minutes, state->clock_12h);
        g_snprintf(subtitle, sizeof subtitle, "%s  -  %s %s", location, day, updated);
    } else {
        g_strlcpy(subtitle, location, sizeof subtitle);
    }

    text(cr, 64, 138, 22, dim, subtitle, FALSE);
    weather_icon(cr, w->icon, 147, 259, 164, fg);
    text(cr, 267, 276, 78, fg, w->temperature, TRUE);
    weather_label(cr, 270, 328, 422, 27, accent, w->conditions, FALSE);

    const char *labels[] = { "Feels like", "Humidity", "Wind" };
    const char *values[] = { w->feels_like, w->humidity, w->wind };
    for (int i = 0; i < 3; i++) {
        int y = 58 + 98 * i;
        rounded_rect(cr, 710, y, 508, 82, 22, fill);
        text(cr, 736, y + 50, 22, dim, labels[i], FALSE);
        weather_label(cr, 895, y + 50, 306, strlen(values[i]) > 19 ? 19 : 24,
                      fg, values[i], TRUE);
    }

    if (!w->count)
        center_text(cr, 640, 464, 24, dim, "Forecast unavailable");

    for (guint i = 0; i < w->count; i++) {
        const WeatherForecast *slot = &w->forecast[i];
        int width = 1172 / w->count;
        int x = 64 + i * width;
        rounded_rect(cr, x, 386, width - 16, 146, 24, fill);
        weather_icon(cr, slot->icon, x + 62, 459, 76, fg);
        g_autofree char *time = format_clock(slot->minute, state->clock_12h);
        text(cr, x + 128, 444, 23, dim, time, FALSE);
        text(cr, x + 128, 493, 30, fg, slot->temperature, TRUE);
    }

    if (*w->status)
        text(cr, 690, 588, 19, accent, w->status, FALSE);
}

static void
draw_calendar(cairo_t *cr, const shell_state *state)
{
    const GDate *date = &state->date;
    const CalendarMonth *month = state->month;
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->accent;
    unsigned ink = state->light ? LIGHT_CARD : COLOR_BG;
    char title[128];
    GDate today = { 0 };
    g_date_set_time_t(&today, time(NULL));

    rounded_rect(cr, 16, 16, 684, 608, 32, card);
    rounded_rect(cr, 716, 16, 548, 608, 32, card);
    g_date_strftime(title, sizeof title, "%B %Y", date);
    weather_label(cr, 48, 91, 326, 32, fg, title, TRUE);
    g_date_strftime(title, sizeof title, "%a, %b %e", date);
    weather_label(cr, 748, 91, 310, 29, fg, title, TRUE);

    GDate weekday = { 0 };
    g_date_set_dmy(&weekday, 1, G_DATE_JANUARY, 2024);
    for (int i = 0; i < 7; i++) {
        char name[48];
        g_date_strftime(name, sizeof name, "%a", &weekday);
        center_text(cr, GRID_X + i * CELL_W + CELL_W / 2, 153, 20, dim, name);
        g_date_add_days(&weekday, 1);
    }

    int offset = first_weekday(date);
    int days = g_date_get_days_in_month(g_date_get_month(date), g_date_get_year(date));
    for (int day = 1; day <= days; day++) {
        int cell = offset + day - 1;
        int x = GRID_X + cell % 7 * CELL_W + CELL_W / 2;
        int y = GRID_Y + cell / 7 * CELL_H + CELL_H / 2;
        gboolean selected = day == g_date_get_day(date);
        gboolean current = day == g_date_get_day(&today) &&
                           g_date_get_month(date) == g_date_get_month(&today) &&
                           g_date_get_year(date) == g_date_get_year(&today);
        if (selected || state->pressed == DAY_HIT + day) {
            rounded_rect(cr, x - 32, y - 32, 64, 64, 32, selected ? accent : fill);
        } else if (current) {
            set_color(cr, accent);
            cairo_set_line_width(cr, 2);
            cairo_new_sub_path(cr);
            cairo_arc(cr, x, y, 30, 0, G_PI * 2);
            cairo_stroke(cr);
        }

        char number[8];
        g_snprintf(number, sizeof number, "%d", day);
        center_text(cr, x, y - 3, 24, selected ? ink : fg, number);
        GPtrArray *events = month ? month->days[day - 1] : NULL;
        if (events) {
            int dots = MIN(3, events->len);
            for (int i = 0; i < dots; i++) {
                CalendarEvent *event = g_ptr_array_index(events, i);
                set_color(cr, selected ? ink : event->color);
                cairo_new_sub_path(cr);
                cairo_arc(cr, x + (2 * i - dots + 1) * 5, y + 18, 3.7, 0, 2 * G_PI);
                cairo_fill(cr);
            }
        }
    }

    if (!state->event_count) {
        const char *message = !month ? "Loading calendars..." :
                              *month->status ? month->status : "No events";
        center_text(cr, 990, 340, 25, dim, message);
        return;
    }

    GPtrArray *events = month->days[g_date_get_day(date) - 1];
    for (int i = 0; i < AGENDA_ROWS && state->event_offset + i < state->event_count; i++) {
        CalendarEvent *event = g_ptr_array_index(events, state->event_offset + i);
        int y = 138 + 126 * i;
        rounded_rect(cr, 740, y, 500, 114, 20, fill);
        rounded_rect(cr, 756, y + 18, 5, 78, 2, event->color);
        g_autofree char *start = event->all_day ? g_strdup("All day") :
                                 format_clock(event->start_minute, state->clock_12h);
        g_autofree char *end = !event->all_day && event->end_minute >= 0 ?
                               format_clock(event->end_minute, state->clock_12h) : NULL;
        g_autofree char *range = end ? g_strdup_printf("%s - %s", start, end) : NULL;
        text(cr, 780, y + 30, 20, accent, range ? range : start, TRUE);
        weather_label(cr, 780, y + 65, 440, 24, fg, event->title, TRUE);
        weather_label(cr, 780, y + 95, 440, 19, dim,
                      *event->location ? event->location : event->source, FALSE);
    }

    if (state->event_count > AGENDA_ROWS) {
        g_snprintf(title, sizeof title, "%d-%d of %d", state->event_offset + 1,
                   MIN(state->event_count, state->event_offset + AGENDA_ROWS), state->event_count);
        center_text(cr, 990, 560, 19, dim, title);
    } else if (*month->status) {
        center_text(cr, 990, 560, 19, dim, month->status);
    }
}

static void
draw_power(cairo_t *cr, const shell_state *state)
{
    BatteryInfo info = battery_get_info(state->battery);
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned accent = state->accent;
    char level[16] = "-";

    if (info.available)
        g_snprintf(level, sizeof level, "%d%%", info.percentage);

    rounded_rect(cr, 16, 16, 1248, 608, 32, state->light ? LIGHT_CARD : COLOR_CARD);
    set_color(cr, accent);
    cairo_set_line_width(cr, 8);
    rounded_path(cr, 530, 142, 210, 104, 18);
    cairo_stroke(cr);
    rounded_rect(cr, 752, 174, 12, 40, 5, accent);
    if (info.available && info.percentage)
        rounded_rect(cr, 542, 154, 1.86 * info.percentage, 80, MIN(6, 0.93 * info.percentage), accent);

    center_text(cr, 640, 340, 76, fg, level);
    center_text(cr, 640, 432, 32, accent, !info.available ? "Battery unavailable" :
                info.charging ? "Charging" : "Not charging");
}

void
render_page(cairo_t *cr, const shell_state *state, const Motion *motion, double rows, double shift)
{
    switch (state->page) {
    case PAGE_HOME:
        draw_map(cr, state, state->right_hand ? SIDEBAR_WIDTH - (int)shift : 0,
                 0, SHELL_WIDTH - SIDEBAR_WIDTH + (int)shift, DASHBOARD_HEIGHT);
        cairo_translate(cr, SIDEBAR_OFFSET(state->right_hand) + (state->right_hand ? -shift : shift), 0);
        draw_sidebar(cr, state, motion, rows);
        break;
    case PAGE_MEDIA:
        draw_media(cr, state);
        break;
    case PAGE_DRAWER:
        break;
    case PAGE_MOTION:
        draw_motion(cr, &state->readings, state->light, state->accent);
        break;
    case PAGE_BATTERY:
        draw_power(cr, state);
        break;
    case PAGE_NAVIGATION:
        draw_map(cr, state, 0, 0, SHELL_WIDTH, DASHBOARD_HEIGHT);
        break;
    case PAGE_TELEPHONY:
    case PAGE_CONFIRM:
    case PAGE_RING:
    case PAGE_LINE:
        draw_telephony(cr, state);
        break;
    case PAGE_CALENDAR:
        draw_calendar(cr, state);
        break;
    case PAGE_WEATHER:
        draw_weather(cr, state);
        break;
    case PAGE_SETTINGS:
    case PAGE_DRIVING:
    case PAGE_ABOUT:
        draw_settings(cr, state);
        break;
    }
}

static void
invalidate(cairo_region_t *region, cairo_surface_t *surface, int x, int y, int w, int h)
{
    int width = cairo_image_surface_get_width(surface);
    int height = cairo_image_surface_get_height(surface);

    int left = x * width / SHELL_WIDTH & ~1;
    int top = y * height / SHELL_HEIGHT & ~1;
    int right = ((x + w) * width + SHELL_WIDTH - 1) / SHELL_WIDTH;
    int bottom = ((y + h) * height + SHELL_HEIGHT - 1) / SHELL_HEIGHT;
    cairo_rectangle_int_t rect = {
        left,
        top,
        MIN(width, (right + 1) & ~1) - left,
        MIN(height, (bottom + 1) & ~1) - top
    };

    cairo_region_union_rectangle(region, &rect);
}

static gboolean
moving(gint64 last, gint64 start, int duration)
{
    /* Include the first settled frame even after a missed deadline. */
    return start && last < start + duration * 1000;
}

static gboolean
music_changed(const MusicInfo *a, const MusicInfo *b)
{
    return a->art != b->art || a->playing != b->playing || strcmp(a->title, b->title) ||
           strcmp(a->artist, b->artist) || strcmp(a->status, b->status);
}

void
damage_update(Shell *shell, const shell_state *state, cairo_surface_t *surface, gint64 now)
{
    Damage *cache = &shell->damage;
    const Motion *motion = &shell->motion;
    const shell_state *old = &cache->previous;
    const WeatherInfo *weather = weather_get_info(state->weather);
    BatteryInfo battery = battery_get_info(state->battery);
    g_autoptr(GDateTime) time = g_date_time_new_now_local();
    int minute = g_date_time_get_hour(time) * 60 + g_date_time_get_minute(time);
    int today = g_date_time_get_day_of_year(time);
    gboolean power = battery.available != cache->battery.available ||
                     battery.percentage != cache->battery.percentage ||
                     battery.charging != cache->battery.charging;
    gboolean forecast = memcmp(weather, &cache->weather, sizeof *weather) != 0;
    gboolean press = moving(cache->last, motion->press_start, 90) && state->pressed >= 0;
    gboolean input = old->pressed != state->pressed || old->focus != state->focus || press;
    gboolean rows = moving(cache->last, motion->rows_start, 180) ||
                    state->note.highlight != old->note.highlight;
    gboolean progress = state->info.has_progress != old->info.has_progress ||
                        state->info.progress != old->info.progress;
    gboolean bell = !!state->note.count != !!old->note.count;
    int sidebar = state->right_hand ? 0 : SHELL_WIDTH - SIDEBAR_WIDTH;
    gboolean full = state->clock_12h != old->clock_12h ||
                    state->wallpaper_revision != old->wallpaper_revision ||
                    state->right_hand != old->right_hand || state->accent != old->accent ||
                    cache->target != surface || motion->page_start == now || state->hidden != old->hidden ||
                    state->light != old->light || state->page != old->page;
    gboolean page = full || moving(cache->last, motion->page_start, 260);

    if (!cache->page || !cairo_region_is_empty(cache->page)) {
        g_clear_pointer(&cache->page, cairo_region_destroy);
        cache->page = cairo_region_create();
    }

    if (!cache->output || !cairo_region_is_empty(cache->output)) {
        g_clear_pointer(&cache->output, cairo_region_destroy);
        cache->output = cairo_region_create();
    }

    if (input && (old->pressed >= FIRST_ROW || state->pressed >= FIRST_ROW ||
                  old->focus >= FIRST_ROW || state->focus >= FIRST_ROW)) {
        if (state->page == PAGE_HOME)
            invalidate(cache->page, surface, sidebar, 0, SIDEBAR_WIDTH, 634);
        else
            page = TRUE;
    }

    switch (state->page) {
    case PAGE_HOME:
        if (moving(cache->last, motion->expand_start, 240))
            invalidate(cache->page, surface, sidebar, 0, SIDEBAR_WIDTH, 634);
        else if (memcmp(&state->call, &old->call, sizeof state->call) ||
                 (!*state->call.path && music_changed(&state->info, &old->info)))
            invalidate(cache->page, surface, sidebar, 0, SIDEBAR_WIDTH, state->list_hidden ? 634 : 384);

        if (!*state->call.path && progress)
            invalidate(cache->page, surface, sidebar + 32, state->list_hidden ? 490 : 242, 356, 10);

        if (rows && !state->list_hidden)
            invalidate(cache->page, surface, sidebar, 384, SIDEBAR_WIDTH, 250);
        break;
    case PAGE_MEDIA:
        page |= music_changed(&state->info, &old->info);
        if (progress)
            invalidate(cache->page, surface, 538, 356, 584, 10);
        break;
    case PAGE_TELEPHONY:
    case PAGE_CONFIRM:
    case PAGE_LINE:
    case PAGE_RING:
        page |= state->recents != old->recents || state->scroll != old->scroll || state->request != old->request ||
                memcmp(&state->call, &old->call, sizeof state->call) ||
                memcmp(&state->contacts, &old->contacts, sizeof state->contacts) ||
                memcmp(&state->selected, &old->selected, sizeof state->selected);
        break;
    case PAGE_CALENDAR:
        page |= cache->today != today || cache->month != (guintptr)state->month ||
                state->event_count != old->event_count;
        break;
    case PAGE_SETTINGS:
    case PAGE_DRIVING:
    case PAGE_ABOUT:
        page |= strcmp(old->status, state->status) != 0 || state->theme != old->theme ||
                state->system_accent != old->system_accent || state->system_wallpaper != old->system_wallpaper;
        break;
    case PAGE_WEATHER:
        page |= forecast;
        break;
    case PAGE_MOTION:
        if (state->readings.heading != old->readings.heading || state->readings.status != old->readings.status)
            invalidate(cache->page, surface, 0, 0, 640, 634);

        if (state->readings.speed != old->readings.speed || state->readings.status != old->readings.status)
            invalidate(cache->page, surface, 640, 0, 640, 634);

        break;
    case PAGE_BATTERY:
        page |= power;
        break;
    case PAGE_DRAWER:
        page |= bell;
        break;
    case PAGE_NAVIGATION:
        break;
    }

    if (page)
        invalidate(cache->page, surface, 0, 0, SHELL_WIDTH, full ? SHELL_HEIGHT : 634);

    cairo_region_union(cache->output, cache->page);
    if (input || bell || state->list_open != old->list_open || state->list_hidden != old->list_hidden ||
        moving(cache->last, motion->dock_start, 190))
        invalidate(cache->output, surface, 0, 636, SHELL_WIDTH, 84);

    if (power || minute != cache->minute)
        invalidate(cache->output, surface, 1118, 636, 162, 84);

    if (forecast)
        invalidate(cache->output, surface, 912, 636, 136, 84);

    if (moving(cache->last, motion->list_start, 200))
        invalidate(cache->output, surface, 0, 0, SHELL_WIDTH, 634);
    else if (state->list_open && rows)
        invalidate(cache->output, surface, state->right_hand ? 0 : 856, 384, 424, 250);

    if (moving(cache->last, motion->banner_start, 230))
        invalidate(cache->output, surface, state->right_hand ? 544 : 40, 0, 700, 196);

    if (cache->target != surface) {
        g_clear_pointer(&cache->target, cairo_surface_destroy);
        cache->target = cairo_surface_reference(surface);
    }

    if (old->info.art != state->info.art) {
        if (old->info.art)
            cairo_surface_destroy(old->info.art);
        if (state->info.art)
            cairo_surface_reference(state->info.art);
    }

    cache->previous = *state;
    cache->weather = *weather;
    cache->battery = battery;
    cache->minute = minute;
    cache->today = today;
    cache->month = (guintptr)state->month;
    cache->last = now;
}
