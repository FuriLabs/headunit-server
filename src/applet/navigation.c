/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/navigation.h"
#include "applet/widgets.h"

#include <math.h>

static void
page(Navigation *nav, OrganicMapsEngine *engine)
{
    nav->rows = 0;
    double route_left = nav->guide.remaining_m;
    double after_turn;

    /*
     * Manoeuvre distances are measured from each turn to the end of the route.
     * Align the live remaining distance with the first upcoming turn before
     * subtracting them to get distances from the current position.
     */
    if (nav->guide.turn_m > 0 && nav->first < nav->count &&
        organicmaps_manoeuvre_remaining(engine, nav->first, &after_turn))
        route_left = after_turn + nav->guide.turn_m;
    if (nav->first + nav->offset >= nav->count)
        nav->offset = 0;

    for (size_t i = nav->first + nav->offset; i < nav->count && nav->rows < TURN_ROWS; i++) {
        double remaining;
        if (!organicmaps_manoeuvre(engine, i, &nav->turns[nav->rows]) ||
            !organicmaps_manoeuvre_remaining(engine, i, &remaining))
            break;

        double distance = route_left - remaining;
        nav->distances[nav->rows++] = MAX(0, distance);
    }
}

void
navigation_update(Navigation *nav, OrganicMapsEngine *engine, gboolean changed)
{
    if (changed || nav->rebuilding) {
        *nav = (Navigation) {
            .open = nav->open
        };

        organicmaps_manoeuvres(engine, &nav->count);
    }

    OrganicMapsGuidance guide = {
        .speed_limit_mps = -1
    };

    if (!organicmaps_guidance(engine, &guide))
        return;

    nav->guide = guide;
    nav->guide.lanes = MIN(guide.lanes, MAX_LANES);
    for (size_t i = 0; i < nav->guide.lanes; i++) {
        if (!organicmaps_lane(engine, i, &nav->lanes[i])) {
            nav->guide.lanes = i;
            break;
        }
    }

    if (!nav->open)
        return;

    /*
     * Find the next manoeuvre by its remaining distance to the destination.
     * The distance decreases along the route, so we have to narrow
     * the candidates before comparing nearby turn types.
     */
    if (guide.turn_m > 0 && guide.remaining_m > 0) {
        double target = guide.remaining_m - guide.turn_m;
        size_t lo = 0, hi = nav->count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            double remaining;
            if (!organicmaps_manoeuvre_remaining(engine, mid, &remaining))
                break;

            if (remaining > target)
                lo = mid + 1;
            else
                hi = mid;
        }

        /* Check nearby turns and favour those matching the live instruction. */
        double best = G_MAXDOUBLE;
        size_t start = lo > 4 ? lo - 4 : 0;
        for (size_t i = start; i < MIN(nav->count, lo + 5); i++) {
            OrganicMapsManoeuvre item;
            double remaining;
            if (!organicmaps_manoeuvre(engine, i, &item) ||
                !organicmaps_manoeuvre_remaining(engine, i, &remaining))
                continue;

            double error = fabs(remaining - target);
            if (!strcmp(item.turn, guide.turn))
                error *= 0.1;
            if (error < best) {
                nav->first = i;
                best = error;
            }
        }
    }

    page(nav, engine);
}

void
navigation_tap(Navigation *nav, OrganicMapsEngine *engine, int x, int y)
{
    if (x < -14 || x >= 814 || y < 12 || y >= 616 ||
        (x >= 714 && x < 794 && y >= 28 && y < 100)) {
        nav->open = FALSE;
        return;
    }

    if (y < 520 || y >= 590)
        return;

    if (x >= 0 && x < 240 && nav->offset)
        nav->offset -= TURN_ROWS;
    else if (x >= 560 && x < 800 && nav->first + nav->offset + TURN_ROWS < nav->count)
        nav->offset += TURN_ROWS;

    page(nav, engine);
}

static void
description(char *out, size_t size, const char *turn, unsigned exit)
{
    const char *value = "Continue";

    if (strstr(turn, "Reached")) {
        value = "Arrive at destination";
    } else if (strstr(turn, "RoundAbout")) {
        if (exit) {
            g_snprintf(out, size, strstr(turn, "Leave") ? "Take exit %u" : "Roundabout - exit %u", exit);
            return;
        }

        value = strstr(turn, "Leave") ? "Leave roundabout" :
                strstr(turn, "Stay") ? "Stay on roundabout" : "Enter roundabout";
    } else if (strstr(turn, "UTurn")) {
        value = "Make a U-turn";
    } else if (strstr(turn, "Left")) {
        value = strstr(turn, "Sharp") ? "Sharp left" : strstr(turn, "Slight") ? "Bear left" :
                strstr(turn, "Exit") ? "Exit left" : "Turn left";
    } else if (strstr(turn, "Right")) {
        value = strstr(turn, "Sharp") ? "Sharp right" : strstr(turn, "Slight") ? "Bear right" :
                strstr(turn, "Exit") ? "Exit right" : "Turn right";
    }

    g_strlcpy(out, value, size);
}

static void
arrow(cairo_t *cr, double x, double y, double scale, const char *way, unsigned color)
{
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, strstr(way, "Left") ? -scale : scale, scale);
    set_color(cr, color);
    cairo_set_line_width(cr, 5);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_new_path(cr);
    double angle = 0;

    if (strstr(way, "Reached")) {
        cairo_move_to(cr, -12, 20);
        cairo_line_to(cr, -12, -20);
        cairo_stroke(cr);
        cairo_rectangle(cr, -12, -20, 30, 20);
        cairo_fill(cr);
        cairo_restore(cr);
        return;
    } else if (strstr(way, "RoundAbout")) {
        cairo_move_to(cr, 0, 21);
        cairo_line_to(cr, 0, 12);
        cairo_arc_negative(cr, 0, 0, 12, G_PI_2, -G_PI_2);
        if (strstr(way, "Leave")) {
            cairo_line_to(cr, 19, -12);
            angle = G_PI_2;
        } else {
            cairo_arc_negative(cr, 0, 0, 12, -G_PI_2, -G_PI);
            angle = G_PI;
        }
    } else if (strstr(way, "Reverse") || strstr(way, "UTurn")) {
        cairo_move_to(cr, -12, 20);
        cairo_line_to(cr, -12, -6);
        cairo_arc(cr, 0, -6, 12, G_PI, 2 * G_PI);
        cairo_line_to(cr, 12, 12);
        angle = G_PI;
    } else if (strstr(way, "Right") || strstr(way, "Left")) {
        gboolean slight = strstr(way, "Slight") || strstr(way, "Exit") || strstr(way, "Merge");
        gboolean sharp = strstr(way, "Sharp") != NULL;
        cairo_move_to(cr, -10, 20);
        cairo_line_to(cr, -10, slight ? 4 : sharp ? -16 : -9);
        cairo_line_to(cr, slight ? 13 : 17, slight ? -19 : sharp ? 11 : -9);
        angle = slight ? G_PI_4 : sharp ? 3 * G_PI_4 : G_PI_2;
    } else {
        cairo_move_to(cr, 0, 20);
        cairo_line_to(cr, 0, -20);
    }

    double tx, ty;
    cairo_get_current_point(cr, &tx, &ty);
    cairo_stroke(cr);
    cairo_translate(cr, tx, ty);
    cairo_rotate(cr, angle);
    cairo_move_to(cr, -10, 10);
    cairo_line_to(cr, 0, 0);
    cairo_line_to(cr, 10, 10);
    cairo_stroke(cr);
    cairo_restore(cr);
}

static int
lane_width(const Navigation *nav)
{
    return MIN(66, (NAV_BANNER_WIDTH - 16) / nav->guide.lanes);
}

gboolean
navigation_banner_hit(int x, int y)
{
    return x >= NAV_BANNER_X && x < NAV_BANNER_X + NAV_BANNER_WIDTH &&
           y >= NAV_BANNER_Y && y < NAV_BANNER_Y + NAV_BANNER_HEIGHT;
}

gboolean
navigation_lanes_hit(const Navigation *nav, int x, int y)
{
    return nav->guide.lanes && x >= NAV_BANNER_X &&
           x < NAV_BANNER_X + (int)nav->guide.lanes * lane_width(nav) + 16 &&
           y >= NAV_LANES_Y && y < NAV_LANES_Y + NAV_LANES_HEIGHT;
}

int
navigation_warning_y(const Navigation *nav)
{
    return nav->guide.lanes ? NAV_LANES_Y + NAV_LANES_HEIGHT + 10 :
                              NAV_BANNER_Y + NAV_BANNER_HEIGHT + 10;
}

static void
lanes(cairo_t *cr, const Navigation *nav, unsigned card, unsigned fg, unsigned accent)
{
    int count = nav->guide.lanes;
    if (!count)
        return;

    int w = lane_width(nav);
    int cy = NAV_LANES_Y + NAV_LANES_HEIGHT / 2;
    rounded_rect(cr, NAV_BANNER_X, NAV_LANES_Y, count * w + 16, NAV_LANES_HEIGHT, 22, card);

    for (int i = 0; i < count; i++) {
        const OrganicMapsLane *lane = &nav->lanes[i];
        int x = NAV_BANNER_X + 8 + i * w;
        gboolean active = lane->recommended[0] && strcmp(lane->recommended, "None");
        if (active) {
            rounded_rect(cr, x + 2, NAV_LANES_Y + 5, w - 4, NAV_LANES_HEIGHT - 10, MIN(15, (w - 4) / 2), accent);
            arrow(cr, x + w / 2, cy, MIN(0.8, (w - 6.0) / 48), lane->recommended, card);
            continue;
        }

        /* The engine returns lane directions as a comma separated list in brackets. */
        const char *begin = strchr(lane->ways, '[');
        g_auto(GStrv) ways = g_strsplit_set(begin ? begin + 1 : lane->ways, ", ]", -1);
        int n = 0;
        for (int j = 0; ways[j]; j++)
            if (*ways[j] && strcmp(ways[j], "None"))
                n++;

        if (!n)
            continue;

        double size = (w - 6.0) / n;
        int k = 0;
        for (int j = 0; ways[j]; j++) {
            if (!*ways[j] || !strcmp(ways[j], "None"))
                continue;
            arrow(cr, x + 3 + (k + 0.5) * size, cy, MIN(0.7, size / 48), ways[j], fg);
            k++;
        }
    }
}

void
navigation_distance(char *out, size_t size, double meters, OrganicMapsUnits units)
{
    meters = MAX(0, meters);
    if (units == OM_IMPERIAL) {
        if (meters >= 1609.344)
            g_snprintf(out, size, "%.1f mi", meters / 1609.344);
        else
            g_snprintf(out, size, "%.0f ft", meters / 0.3048);
    } else if (meters >= 1000) {
        g_snprintf(out, size, "%.1f km", meters / 1000);
    } else {
        g_snprintf(out, size, "%.0f m", meters);
    }
}

void
navigation_draw(cairo_t *cr, const Navigation *nav, OrganicMapsUnits units, int width, unsigned card,
                unsigned bg, unsigned fg, unsigned accent)
{
    char distance[32], turn[96];
    const OrganicMapsGuidance *guide = &nav->guide;

    if (!nav->open) {
        rounded_rect(cr, NAV_BANNER_X, NAV_BANNER_Y, NAV_BANNER_WIDTH, NAV_BANNER_HEIGHT, 24, card);
        if (nav->rebuilding) {
            center_text(cr, NAV_BANNER_X + NAV_BANNER_WIDTH / 2,
                        NAV_BANNER_Y + NAV_BANNER_HEIGHT / 2, 24, fg, "Rerouting...");
            return;
        }

        description(turn, sizeof turn, guide->turn, guide->exit_number);
        navigation_distance(distance, sizeof distance, guide->turn_m, units);
        rounded_rect(cr, NAV_BANNER_X + 10, NAV_BANNER_Y + 10, 66, 66, 20, bg);
        arrow(cr, NAV_BANNER_X + 43, NAV_BANNER_Y + 43, 0.94, guide->turn, accent);

        const char *street = guide->next_street[0] ? guide->next_street : guide->street;
        int tx = NAV_BANNER_X + 88;
        g_autofree char *detail = g_strdup_printf("%s%s%s", distance, street[0] ? " - " : "", street);
        cairo_save(cr);
        cairo_rectangle(cr, tx, NAV_BANNER_Y + 8, NAV_BANNER_WIDTH - 104, NAV_BANNER_HEIGHT - 16);
        cairo_clip(cr);
        text(cr, tx, NAV_BANNER_Y + 34, 22, accent, turn, TRUE);
        text(cr, tx, NAV_BANNER_Y + 64, 20, fg, detail, FALSE);
        cairo_restore(cr);
        lanes(cr, nav, card, fg, accent);
        return;
    }

    int left = (width - 800) / 2;
    rounded_rect(cr, left - 14, 12, 828, 604, 34, card);
    text(cr, left + 22, 74, 28, fg, "Upcoming turns", TRUE);
    rounded_rect(cr, left + 714, 28, 80, 72, 28, bg);
    cairo_save(cr);
    cairo_translate(cr, left + 754, 64);
    set_color(cr, fg);
    cairo_set_line_width(cr, 4);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, -10, -10);
    cairo_line_to(cr, 10, 10);
    cairo_move_to(cr, -10, 10);
    cairo_line_to(cr, 10, -10);
    cairo_stroke(cr);
    cairo_restore(cr);

    if (!nav->rows)
        center_text(cr, width / 2, 300, 25, fg, "No upcoming turns");

    for (size_t i = 0; i < nav->rows; i++) {
        int y = 120 + 96 * i;
        const OrganicMapsManoeuvre *item = &nav->turns[i];
        description(turn, sizeof turn, item->turn, item->exit_number);
        navigation_distance(distance, sizeof distance, nav->distances[i], units);
        rounded_rect(cr, left, y, 800, 86, 22, bg);
        arrow(cr, left + 50, y + 43, 1.05, item->turn, accent);
        text(cr, left + 102, y + 51, 26, fg, turn, TRUE);
        center_text(cr, left + 700, y + 43, 24, fg, distance);
    }

    if (nav->offset) {
        rounded_rect(cr, left, 520, 240, 70, 25, bg);
        center_text(cr, left + 120, 555, 24, fg, "<");
    }

    if (nav->first + nav->offset + nav->rows < nav->count) {
        rounded_rect(cr, left + 560, 520, 240, 70, 25, bg);
        center_text(cr, left + 680, 555, 24, fg, ">");
    }

    char range[64];
    g_snprintf(range, sizeof range, "%zu remaining", nav->count - nav->first);
    center_text(cr, width / 2, 555, 22, fg, range);
}
