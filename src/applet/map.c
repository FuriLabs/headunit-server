/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/map.h"
#include "applet/navigation.h"
#include "applet/settings.h"
#include "applet/widgets.h"

#include <gio/gio.h>
#include <math.h>

#define ROWS 4
#define SEARCH_RESULTS 60
#define SEARCH_PREVIEW_LIMIT 10
#define SEARCH_PREVIEWS 3
#define SEARCH_ROWS 4
#define SEARCH_DELAY (250 * G_TIME_SPAN_MILLISECOND)
#define SEARCH_RADIUS 30000
#define SEARCH_VIEW_RADIUS 5000

#define PANEL_WIDTH 580
#define PANEL_HEIGHT 70
#define PANEL_ACTION 50
#define GUIDANCE_PANEL_WIDTH 640
#define GUIDANCE_PANEL_HEIGHT 78
#define GUIDANCE_PANEL_ACTION 54
#define PANEL_INSET 10
#define PANEL_GAP 8
#define CONTROL_X 20
#define CONTROL_WIDTH 64
#define CONTROL_HEIGHT 64
#define CONTROL_STEP 76
#define MAP_MARGIN 20
#define ROW_GAP 12
#define SPEED_WIDTH 80
#define SPEED_LIMIT_SIZE 64
#define CREDIT_WIDTH 332
#define CREDIT_HEIGHT 28
#define CREDIT_SPLIT 202
#define OVERLAY_DURATION (180 * G_TIME_SPAN_MILLISECOND)
#define COVERAGE_HEIGHT 60
#define COVERAGE_WIDTH 540
#define COVERAGE_BADGE_WIDTH 136
#define COVERAGE_ZOOM 9
#define COVERAGE_SETTLE (500 * G_TIME_SPAN_MILLISECOND)
#define COVERAGE_REFRESH (500 * G_TIME_SPAN_MILLISECOND)
#define REGION_RETRY (5 * G_TIME_SPAN_MINUTE)
#define REGION_PENDING (2 * G_TIME_SPAN_SECOND)
#define OPTION_ZOOM_Y 108
#define OPTION_CAMERA_Y 188
#define OPTION_UNITS_Y 268
#define OPTION_CREDITS_Y 393
#define SHEET_TAB_WIDTH 240
#define SEARCH_SPACE_WIDTH 300
#define SEARCH_EXTRA_X 312
#define SEARCH_EXTRA_STEP 80
#define SEARCH_EXTRA_WIDTH 72
#define SEARCH_ROW_Y 120
#define SEARCH_ROW_STEP 94
#define SEARCH_FOOTER_Y 520
#define SEARCH_BACKSPACE_X 568
#define SEARCH_SUBMIT_X 684
#define OVERVIEW_SAMPLES 2048
#define RECENTER_ZOOM 16
#define PERSPECTIVE_ZOOM 17
#define RECENTER_TIMEOUT (3 * G_TIME_SPAN_SECOND)
#define RECENTER_SETTLE (150 * G_TIME_SPAN_MILLISECOND)
#define RECENTER_FINAL_TIMEOUT G_TIME_SPAN_SECOND
#define RECENTER_TOLERANCE_M 10.0
#define ROUTE_CHOICES 4
#define ROUTE_MENU_HEADER 48
#define ROUTE_MENU_ROW 72
#define ROUTE_MENU_DURATION (180 * G_TIME_SPAN_MILLISECOND)
#define ROUTE_MENU_SLIDE 16
#define ROUTE_MENU_PADDING 8
#define ROUTE_MENU_REFRESH G_TIME_SPAN_SECOND
#define AVOID_MENU_HEADER 48
#define AVOID_MENU_ROW 58
#define AVOID_MENU_FOOTER 64
#define AVOID_MENU_PADDING 8

enum {
    HISTORY,
    BOOKMARKS,
    FAVOURITES,
    OPTIONS
};

enum {
    ICON_SEARCH,
    ICON_BOOKMARK,
    ICON_SETTINGS,
    ICON_NO_LOCATION,
    ICON_PLUS,
    ICON_MINUS,
    ICON_LOCATION,
    ICON_ZOOM_OUT,
    ICON_ROUTE,
    ICON_START,
    ICON_STOP,
    ICON_CLOSE,
    ICON_POINT,
    ICON_WAIT,
    ICON_BACKSPACE,
    ICON_OVERVIEW,
    ICON_FAVOURITE,
    ICON_HISTORY
};

typedef enum {
    BROWSE,
    KEYBOARD,
    PLACES,
    PIN,
    BUILDING,
    PREVIEW,
    GUIDANCE
} MapMode;

typedef struct {
    headunit_touch_action action;
    int x;
    int y;
    int width;
    double scale;
} MapTouch;

typedef struct {
    cairo_rectangle_int_t body;
    cairo_rectangle_int_t action;
    cairo_rectangle_int_t close;
    cairo_rectangle_int_t avoidance;
    cairo_rectangle_int_t overview;
} PanelLayout;

typedef struct {
    gint64 at;
    gboolean accepted;
} RegionAttempt;

struct map {
    GAsyncQueue *input;
    OrganicMapsEngine *engine;
    cairo_surface_t *frame;
    uint64_t serial;
    guint64 revision;
    gboolean started;
    gboolean light;
    gboolean style_ready;
    gboolean perspective;
    gboolean perspective_active;
    GSettings *settings;
    gboolean fresh;
    gboolean pressed;
    gboolean dragged;
    gboolean pan_allowed;
    gboolean centered;
    gboolean located;
    gboolean stale;
    gint64 recenter_until;
    gint64 recenter_changed_at;
    OrganicMapsCoordinate recenter_target;
    int recenter_zoom;
    MapMode recenter_mode;
    gboolean recenter_finishing;
    int start_x;
    int start_y;
    int last_x;
    int last_y;
    OrganicMapsFix fix;
    OrganicMapsPlace destination;
    OrganicMapsPlace places[SEARCH_RESULTS];
    OrganicMapsSuggestion completions[SEARCH_PREVIEWS];
    int search_offset;
    gboolean search_stale;
    gboolean search_dirty;
    gboolean search_building_only;
    gboolean choosing_start;
    gboolean manual;
    gboolean searching;
    gboolean failed;
    gboolean no_regions;
    gint64 search_at;
    gint64 coverage_at;
    gint64 coverage_idle_at;
    gint64 region_checked;
    OrganicMapsCoordinate region_position;
    GHashTable *region_attempts;
    int suggestions;
    char coverage[160];
    char coverage_activity[24];
    Navigation nav;
    unsigned avoid;
    unsigned avoid_draft;
    gboolean avoid_open;
    char avoid_error[96];
    OrganicMapsCoordinate route_start;
    gboolean resume_guidance;
    size_t variant;
    OrganicMapsAlternative routes[ROUTE_CHOICES];
    size_t route_count;
    gint64 routes_at;
    gboolean routes_open;
    gint64 routes_animation_at;
    double routes_progress;
    gboolean route_error;
    gboolean clock_12h;
    gboolean overview;
    gint64 arrival_minute;
    MapMode mode;
    OrganicMapsSpeedCamera camera;
    OrganicMapsPreferences prefs;
    OrganicMapsPlace items[ROWS];
    uint64_t ids[ROWS];
    size_t offset;
    size_t total;
    gboolean sheet;
    int tab;
    int rows;
    int count;
    char query[512];
    char status[160];
    char failure[160];
    Map *overlay_snapshot;
    Map *overlay_previous;
    int overlay_kind;
    gint64 overlay_at;
    double overlay_progress;
    guint64 overlay_revision;
};

static const unsigned exclusions[] = {
    OM_AVOID_TOLL,
    OM_AVOID_MOTORWAY,
    OM_AVOID_FERRY,
    OM_AVOID_UNPAVED
};

static const char *roads[] = {
    "Tolls",
    "Highways",
    "Ferries",
    "Unpaved"
};

static const char *tabs[] = {
    "History",
    "Bookmarks",
    "Favourites"
};

static const int tab_icons[] = {
    ICON_HISTORY,
    ICON_BOOKMARK,
    ICON_FAVOURITE
};

static const char keys[] = "1234567890QWERTYUIOPASDFGHJKL-ZXCVBNM.,'";
static const char extra_keys[] = "+/#";

static gboolean
contains(cairo_rectangle_int_t rect, int x, int y)
{
    return x >= rect.x && x < rect.x + rect.width &&
           y >= rect.y && y < rect.y + rect.height;
}

static int
row_y(void)
{
    return DASHBOARD_HEIGHT - MAP_MARGIN - PANEL_HEIGHT;
}

static cairo_rectangle_int_t
control_rect(int index)
{
    return (cairo_rectangle_int_t) {
        CONTROL_X,
        row_y() + (PANEL_HEIGHT - CONTROL_HEIGHT) / 2 - (2 - index) * CONTROL_STEP,
        CONTROL_WIDTH,
        CONTROL_HEIGHT
    };
}

static cairo_rectangle_int_t
speed_rect(int width)
{
    return (cairo_rectangle_int_t) {
        width - MAP_MARGIN - SPEED_WIDTH,
        row_y(),
        SPEED_WIDTH,
        PANEL_HEIGHT
    };
}

static cairo_rectangle_int_t
limit_rect(int width)
{
    cairo_rectangle_int_t speed = speed_rect(width);
    return (cairo_rectangle_int_t) {
        speed.x + (speed.width - SPEED_LIMIT_SIZE) / 2,
        speed.y - ROW_GAP - SPEED_LIMIT_SIZE,
        SPEED_LIMIT_SIZE,
        SPEED_LIMIT_SIZE
    };
}

static PanelLayout
panel_layout(const Map *map, int width)
{
    gboolean guidance = map->mode == GUIDANCE;
    int height = guidance ? GUIDANCE_PANEL_HEIGHT : PANEL_HEIGHT;
    int size = guidance ? GUIDANCE_PANEL_ACTION : PANEL_ACTION;
    int left = CONTROL_X + CONTROL_WIDTH + ROW_GAP;
    int right = speed_rect(width).x - ROW_GAP;
    int w = MIN(guidance ? GUIDANCE_PANEL_WIDTH : PANEL_WIDTH, right - left);
    int x = right - w;
    int y = DASHBOARD_HEIGHT - MAP_MARGIN - height;
    int button_y = y + (height - size) / 2;
    PanelLayout layout = {
        .body = {
            x,
            y,
            w,
            height
        }
    };

    right = x + w - PANEL_INSET;
    if (!guidance) {
        layout.close = (cairo_rectangle_int_t) {
            right - size,
            button_y,
            size,
            size
        };

        right = layout.close.x - PANEL_GAP;
    }

    layout.action = (cairo_rectangle_int_t) {
        right - size,
        button_y,
        size,
        size
    };

    if (map->mode == PIN || map->mode == PREVIEW || guidance) {
        layout.avoidance = (cairo_rectangle_int_t) {
            layout.action.x - PANEL_GAP - size,
            button_y,
            size,
            size
        };
    }

    if (guidance) {
        layout.overview = (cairo_rectangle_int_t) {
            layout.avoidance.x - PANEL_GAP - size,
            button_y,
            size,
            size
        };
    }

    return layout;
}

static gboolean
avoidance_available(const Map *map)
{
    return (map->mode == PIN || map->mode == PREVIEW || map->mode == GUIDANCE) &&
           !map->nav.rebuilding;
}

static cairo_rectangle_int_t
avoidance_rect(const Map *map, int width)
{
    cairo_rectangle_int_t rect = panel_layout(map, width).body;
    int height = AVOID_MENU_HEADER + G_N_ELEMENTS(exclusions) * AVOID_MENU_ROW + AVOID_MENU_FOOTER;
    rect.y -= height + PANEL_GAP;
    rect.height = height;
    return rect;
}

static cairo_rectangle_int_t
avoidance_row(const Map *map, int width, size_t index)
{
    cairo_rectangle_int_t rect = avoidance_rect(map, width);
    return (cairo_rectangle_int_t) {
        rect.x + AVOID_MENU_PADDING,
        rect.y + AVOID_MENU_HEADER + (int)index * AVOID_MENU_ROW,
        rect.width - AVOID_MENU_PADDING * 2,
        AVOID_MENU_ROW - 6
    };
}

static cairo_rectangle_int_t
avoidance_button(const Map *map, int width, gboolean apply)
{
    cairo_rectangle_int_t rect = avoidance_rect(map, width);
    int w = (rect.width - AVOID_MENU_PADDING * 3) / 2;
    return (cairo_rectangle_int_t) {
        rect.x + AVOID_MENU_PADDING + (apply ? w + AVOID_MENU_PADDING : 0),
        rect.y + rect.height - PANEL_ACTION - AVOID_MENU_PADDING,
        w,
        PANEL_ACTION
    };
}

static gboolean
routes_available(const Map *map)
{
    return (map->mode == PREVIEW || map->mode == GUIDANCE) &&
           !map->nav.rebuilding && map->route_count;
}

static cairo_rectangle_int_t
routes_rect(const Map *map, int width)
{
    cairo_rectangle_int_t rect = panel_layout(map, width).body;
    int height = ROUTE_MENU_HEADER + ROUTE_MENU_PADDING +
                 (int)map->route_count * ROUTE_MENU_ROW;

    rect.y -= height + PANEL_GAP;
    rect.height = height;
    return rect;
}

static cairo_rectangle_int_t
route_row(const Map *map, int width, size_t index)
{
    cairo_rectangle_int_t rect = routes_rect(map, width);
    return (cairo_rectangle_int_t) {
        rect.x + ROUTE_MENU_PADDING,
        rect.y + ROUTE_MENU_HEADER + (int)index * ROUTE_MENU_ROW,
        rect.width - ROUTE_MENU_PADDING * 2,
        ROUTE_MENU_ROW - 6
    };
}

static int
control_at(int x, int y)
{
    for (int i = 0; i < 3; i++)
        if (contains(control_rect(i), x, y))
            return i;

    return -1;
}

static cairo_rectangle_int_t
perspective_rect(void)
{
    cairo_rectangle_int_t rect = control_rect(0);
    rect.y -= CONTROL_STEP;
    return rect;
}

static cairo_rectangle_int_t
pin_button_rect(int index)
{
    return (cairo_rectangle_int_t) {
        CONTROL_X + 88 * index,
        MAP_MARGIN,
        CONTROL_WIDTH,
        CONTROL_HEIGHT
    };
}

static gboolean
coverage_available(const Map *map)
{
    return !map->sheet && !map->nav.open && !map->routes_open && !map->avoid_open &&
           (map->mode == BROWSE || map->mode >= PIN);
}

static cairo_rectangle_int_t
coverage_rect(const Map *map, int width)
{
    int y = MAP_MARGIN + CONTROL_HEIGHT + ROW_GAP;
    if (map->mode == GUIDANCE) {
        y = navigation_warning_y(&map->nav);
        if (map->camera.visible && map->located && !map->stale)
            y += 68 + 6;
    }

    return (cairo_rectangle_int_t) {
        CONTROL_X,
        y,
        MIN(COVERAGE_WIDTH, width - 2 * MAP_MARGIN),
        COVERAGE_HEIGHT
    };
}

static cairo_rectangle_int_t
credit_rect(const Map *map, int width)
{
    int x = width - MAP_MARGIN - CREDIT_WIDTH;
    int y = MAP_MARGIN;

    cairo_rectangle_int_t favourite = pin_button_rect(1);
    if ((map->mode == PIN && x < favourite.x + favourite.width + ROW_GAP) ||
        (map->mode == PREVIEW && x < 250))
        y = 100;

    return (cairo_rectangle_int_t) {
        x,
        y,
        CREDIT_WIDTH,
        CREDIT_HEIGHT
    };
}

static void
open_credit(gboolean organic)
{
    g_autoptr(GError) error = NULL;
    const char *uri = organic ? "https://organicmaps.app" : "https://openstreetmap.org/copyright";
    if (!g_app_info_launch_default_for_uri(uri, NULL, &error))
        g_warning("Map data licence: %s", error->message);
}

static gboolean
speed_visible(const Map *map)
{
    return map->located && isfinite(map->fix.speed) && map->fix.speed >= 0;
}

static double
speed_value(const Map *map, double mps)
{
    return mps * (map->prefs.units == OM_IMPERIAL ? 3600.0 / 1609.344 : 3.6);
}

static void
read_frame(Map *map)
{
    /* The engine writes directly into the Cairo surface and only returns new frames. */
    cairo_surface_flush(map->frame);
    int stride = cairo_image_surface_get_stride(map->frame);
    if (organicmaps_frame(map->engine, cairo_image_surface_get_data(map->frame),
                          stride * DASHBOARD_HEIGHT, stride, &map->serial)) {
        cairo_surface_mark_dirty(map->frame);
        map->revision++;
    }

    map->fresh = FALSE;
}

static void
clear_routes(Map *map)
{
    if (map->routes_open)
        map->pressed = FALSE;
    map->route_count = 0;
    map->variant = 0;
    map->routes_open = FALSE;
    map->routes_animation_at = 0;
    map->routes_progress = 0;
    map->route_error = FALSE;
    map->routes_at = 0;
}

static void
refresh_routes(Map *map)
{
    OrganicMapsAlternative routes[ROUTE_CHOICES] = { 0 };
    size_t count = 0;
    if (!organicmaps_alternatives(map->engine, routes, G_N_ELEMENTS(routes), &count))
        count = 0;

    /*
     * The engine returns the active route first and filters out alternatives
     * that can no longer be joined from the current position during guidance.
     */
    if (count && map->route_count && routes[0].route_id != map->routes[0].route_id) {
        map->routes_open = FALSE;
        map->pressed = FALSE;
    }

    map->route_count = MIN(count, G_N_ELEMENTS(map->routes));
    memcpy(map->routes, routes, sizeof map->routes);
    map->variant = map->route_count ? map->routes[0].index : 0;
    map->routes_at = g_get_monotonic_time() + ROUTE_MENU_REFRESH;
    if (!map->route_count && map->routes_open) {
        map->routes_open = FALSE;
        map->pressed = FALSE;
    }

    map->revision++;
}

static gboolean
map_style(Map *map, gboolean light, gboolean perspective)
{
    if (map->style_ready && map->light == light && map->perspective_active == perspective)
        return TRUE;

    if (!organicmaps_style(map->engine, !light, perspective, TRUE))
        return FALSE;

    map->light = light;
    map->perspective_active = perspective;
    map->style_ready = TRUE;
    map->revision++;
    return TRUE;
}

static void
update_view(Map *map, gboolean light)
{
    gboolean perspective = map->perspective && map->mode == GUIDANCE && !map->overview &&
                           (!map->recenter_until || map->perspective_active);
    map_style(map, light, perspective);
}

static gboolean
follow_route(Map *map)
{
    map_style(map, map->light, map->perspective);
    if (organicmaps_follow(map->engine))
        return TRUE;

    map_style(map, map->light, FALSE);
    return FALSE;
}

static void
set_perspective(Map *map, gboolean perspective)
{
    if (map->perspective == perspective)
        return;

    map->perspective = perspective;
    if (map->settings)
        g_settings_set_boolean(map->settings, "map-perspective", perspective);

    map->revision++;
}

static void
route_changed(Map *map, gboolean geometry)
{
    if (map->mode != BUILDING && map->mode != PREVIEW && map->mode != GUIDANCE)
        return;

    OrganicMapsRoute route;
    if (!organicmaps_route_status(map->engine, &route))
        return;

    if (!route.ready || route.finished || route.rebuilding || route.building) {
        map->nav.open = FALSE;
        map->avoid_open = FALSE;
        clear_routes(map);
    }

    if (route.finished) {
        organicmaps_stop(map->engine);
        map->mode = PIN;
        map->resume_guidance = FALSE;
        map->nav = (Navigation) { 0 };
        map->overview = FALSE;
        g_strlcpy(map->status, "You have arrived", sizeof map->status);
    } else if (route.rebuilding || route.building) {
        map->nav.rebuilding = route.rebuilding || map->resume_guidance;
        g_strlcpy(map->status, map->nav.rebuilding ? "Rerouting..." : "Finding route...", sizeof map->status);
    } else if (route.ready) {
        if (map->nav.rebuilding)
            map->overview = FALSE;

        if (map->mode == BUILDING) {
            map->mode = PREVIEW;
            map->nav.open = map->manual;
        }

        map->status[0] = 0;
        if (map->resume_guidance) {
            /* resume following as soon as it is ready. */
            map->resume_guidance = FALSE;
            if (route.following || follow_route(map)) {
                map->centered = TRUE;
                map->recenter_until = 0;
            } else {
                map->mode = PREVIEW;
                g_strlcpy(map->status, "Could not resume guidance", sizeof map->status);
            }
            geometry = TRUE;
        }
        navigation_update(&map->nav, map->engine, geometry || map->mode == PREVIEW);
        if (geometry || !map->route_count) {
            /* Do not change the row under a finger during a route rebuild. */
            if (map->routes_open && map->pressed) {
                map->routes_open = FALSE;
                map->pressed = FALSE;
            }
            refresh_routes(map);
        }
    } else if (route.result != OM_ROUTE_PENDING) {
        char id[256];
        gboolean rerouting = map->resume_guidance;
        map->mode = PIN;
        map->overview = FALSE;
        map->manual = FALSE;
        /* Keep the intention to resume so adjusting the exclusions can retry guidance. */
        map->nav = (Navigation) { 0 };

        if (route.missing && organicmaps_missing(map->engine, 0, id, sizeof id))
            g_snprintf(map->status, sizeof map->status, "Missing map: %s", id);
        else
            g_strlcpy(map->status, rerouting ? "No route found. Adjust avoidances." :
                      "No route found. Check regional maps.", sizeof map->status);
    }

    map->revision++;
}

static gboolean
group(Map *map, int tab, OrganicMapsGroup *result)
{
    size_t count;
    if (!organicmaps_group_count(map->engine, &count))
        return FALSE;

    for (size_t i = 0; i < count; i++) {
        if (organicmaps_group(map->engine, i, result) && !strcmp(result->name, tabs[tab]))
            return TRUE;
    }

    return FALSE;
}

static void
load_sheet(Map *map)
{
    OrganicMapsGroup category = { 0 };
    size_t count = 0;

    if (map->tab == HISTORY)
        organicmaps_history_count(map->engine, &count);
    else if (group(map, map->tab, &category))
        count = category.bookmarks;

    map->total = count;
    /* Deleting entries may leave the current page past the end of the list. */
    if (map->offset >= count)
        map->offset = count ? (count - 1) / ROWS * ROWS : 0;

    map->rows = 0;
    for (size_t i = map->offset; i < count && map->rows < ROWS; i++) {
        OrganicMapsPlace *place = &map->items[map->rows];
        *place = (OrganicMapsPlace) { 0 };
        if (map->tab == HISTORY) {
            char locale[64];
            if (!organicmaps_history_get(map->engine, i, locale, sizeof locale,
                                         place->name, sizeof place->name))
                break;
        } else {
            OrganicMapsBookmark item;
            if (!organicmaps_bookmark(map->engine, category.id, i, &item))
                break;

            place->position = item.position;
            g_strlcpy(place->name, item.name, sizeof place->name);
            map->ids[map->rows] = item.id;
        }

        map->rows++;
    }
}

static void
check_local_maps(Map *map)
{
    size_t count;
    if (organicmaps_local_maps(map->engine, &count)) {
        OrganicMapsLocalMap local;
        /* World maps alone do not provide regional street-level search. */
        map->no_regions = TRUE;
        for (size_t i = 0; i < count; i++) {
            if (organicmaps_local_map(map->engine, i, &local) &&
                strcmp(local.id, "World") && strcmp(local.id, "WorldCoasts")) {
                map->no_regions = FALSE;
                break;
            }
        }
    }
}

static gboolean
region_missing(const OrganicMapsRegion *region)
{
    return region->leaf && (region->status == OM_ABSENT || region->status == OM_FAILED);
}

static RegionAttempt *
region_attempt(const Map *map, const char *id)
{
    return map->region_attempts ? g_hash_table_lookup(map->region_attempts, id) : NULL;
}

static gboolean
request_region(Map *map, const OrganicMapsRegion *region, gint64 now)
{
    if (!region_missing(region))
        return FALSE;

    if (!map->region_attempts)
        map->region_attempts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);

    RegionAttempt *attempt = region_attempt(map, region->id);
    if (attempt && now - attempt->at < REGION_RETRY)
        return FALSE;

    if (!attempt) {
        attempt = g_new0(RegionAttempt, 1);
        g_hash_table_insert(map->region_attempts, g_strdup(region->id), attempt);
    }

    attempt->at = now;
    OrganicMapsMapAction action = region->status == OM_FAILED ? OM_RETRY : OM_DOWNLOAD;
    attempt->accepted = organicmaps_manage(map->engine, region->id, action);
    if (!attempt->accepted)
        g_warning("Could not download %s: %s", region->id, organicmaps_error());

    return attempt->accepted;
}

static void
check_region(Map *map, gint64 now)
{
    OrganicMapsCoordinate position = map->fix.position;
    OrganicMapsCoordinate previous = map->region_position;

    /* Don't look up the region on every fix unless enough time or distance has passed. */
    if (map->region_checked && now - map->region_checked < 60 * G_USEC_PER_SEC &&
        organicmaps_distance(previous.latitude, previous.longitude,
                             position.latitude, position.longitude) < 500)
        return;

    map->region_checked = now;
    map->region_position = position;

    OrganicMapsRegion region;
    if (organicmaps_region_at(map->engine, position, &region))
        request_region(map, &region, now);
}

static void
schedule_coverage(Map *map, gint64 at)
{
    if (!map->coverage_at || map->coverage_at > at)
        map->coverage_at = at;
}

static void
check_coverage(Map *map, gint64 now)
{
    char message[sizeof map->coverage] = { 0 };
    char activity[sizeof map->coverage_activity] = { 0 };
    OrganicMapsCamera camera;
    OrganicMapsRegion area;

    map->coverage_at = 0;
    if (organicmaps_camera(map->engine, &camera) && camera.zoom > COVERAGE_ZOOM &&
        organicmaps_region_at(map->engine, camera.center, &area)) {
        if (region_missing(&area)) {
            if (coverage_available(map) && !map->pressed && !map->recenter_until &&
                now >= map->coverage_idle_at) {
                if (request_region(map, &area, now)) {
                    OrganicMapsRegion refreshed;
                    if (organicmaps_region(map->engine, area.id, &refreshed))
                        area = refreshed;
                }
            } else {
                schedule_coverage(map, MAX(now + COVERAGE_REFRESH, map->coverage_idle_at));
            }
        }

        OrganicMapsMapStatus status = area.status;
        RegionAttempt *attempt = region_attempt(map, area.id);
        if (region_missing(&area) && attempt) {
            /* The storage status may lag just after accepting a request. */
            if (status == OM_ABSENT && attempt->accepted && now - attempt->at < REGION_PENDING)
                status = OM_QUEUED;
            else if (!attempt->accepted)
                status = OM_FAILED;

            schedule_coverage(map, MAX(now + COVERAGE_REFRESH, attempt->at + REGION_RETRY));
        }

        const char *name = area.name[0] ? area.name : area.id;
        const char *prefix = NULL;

        switch (status) {
        case OM_ABSENT:
            prefix = "Missing map";
            break;
        case OM_FAILED:
            prefix = "Download failed";
            break;
        case OM_QUEUED:
            prefix = "Missing map";
            g_strlcpy(activity, "Queued", sizeof activity);
            break;
        case OM_DOWNLOADING:
            prefix = area.total ? "Downloading" : "Missing map";
            if (area.total) {
                int percent = (int)(100.0 * MIN(1.0, (double)area.received / area.total));
                g_snprintf(activity, sizeof activity, "%d%%", percent);
            } else {
                g_strlcpy(activity, "Downloading", sizeof activity);
            }
            break;
        case OM_APPLYING:
            prefix = "Missing map";
            g_strlcpy(activity, "Installing", sizeof activity);
            break;
        default:
            break;
        }

        if (prefix) {
            const char *end;
            g_snprintf(message, sizeof message, "%s: %s", prefix, name);
            if (!g_utf8_validate(message, -1, &end))
                message[end - message] = 0;
        }

        if (activity[0])
            schedule_coverage(map, now + COVERAGE_REFRESH);
    }

    if (strcmp(map->coverage, message) || strcmp(map->coverage_activity, activity)) {
        g_strlcpy(map->coverage, message, sizeof map->coverage);
        g_strlcpy(map->coverage_activity, activity, sizeof map->coverage_activity);
        map->revision++;
    }
}

static void
cancel_search(Map *map)
{
    if (map->searching)
        organicmaps_cancel_search(map->engine);

    map->searching = FALSE;
    map->failed = FALSE;
    map->search_at = 0;
    map->search_dirty = FALSE;
}

static void
clear_search_results(Map *map)
{
    map->search_stale = FALSE;
    map->search_building_only = FALSE;
    map->search_offset = 0;
    map->suggestions = 0;
    map->count = 0;
}

static void
cancel_query(Map *map)
{
    cancel_search(map);
    clear_search_results(map);
}

static void
begin_query(Map *map, gboolean start)
{
    cancel_query(map);
    map->choosing_start = start;
    map->query[0] = 0;
    map->mode = KEYBOARD;
}

static gboolean
search_area(Map *map, OrganicMapsSearchOptions *options)
{
    OrganicMapsCamera camera;
    options->radius = SEARCH_RADIUS;
    if (map->choosing_start) {
        options->position = map->destination.position;
        return TRUE;
    }

    /* A manually explored map should rank results near the viewport */
    if ((!map->centered || !map->located) && organicmaps_camera(map->engine, &camera)) {
        options->position = camera.center;
        options->radius = SEARCH_VIEW_RADIUS;
        return TRUE;
    }

    if (map->located) {
        options->position = map->fix.position;
        return TRUE;
    }

    return FALSE;
}

static void
schedule_search(Map *map)
{
    cancel_search(map);
    g_autofree char *query = g_strdup(map->query);
    if (*g_strstrip(query)) {
        /* Keep the old previews visible but do not allow selecting an outdated match. */
        map->search_stale = TRUE;
        map->search_at = g_get_monotonic_time() + SEARCH_DELAY;
    } else {
        clear_search_results(map);
    }
}

static void
search(Map *map, gboolean submit)
{
    cancel_search(map);
    g_autofree char *query = g_strdup(map->query);
    if (!*g_strstrip(query)) {
        clear_search_results(map);
        return;
    }

    if (submit)
        map->mode = PLACES;

    map->search_offset = 0;
    OrganicMapsSearchOptions options = {
        .limit = submit ? SEARCH_RESULTS : SEARCH_PREVIEW_LIMIT,
        .flags = submit ? 0 : OM_SEARCH_AUTOCOMPLETE
    };

    if (!search_area(map, &options)) {
        clear_search_results(map);
        map->failed = TRUE;
        map->revision++;
        return;
    }

    map->search_stale = TRUE;
    map->searching = organicmaps_search(map->engine, map->query, NULL, &options);
    map->failed = !map->searching;
    if (map->failed)
        clear_search_results(map);
    else if (submit)
        organicmaps_history_add(map->engine, NULL, map->query);

    map->revision++;
}

static void
read_search_results(Map *map)
{
    map->search_dirty = FALSE;

    OrganicMapsPlace places[SEARCH_RESULTS];
    OrganicMapsSuggestion completions[SEARCH_PREVIEWS];
    OrganicMapsSearchStatus status;
    size_t limit = map->mode == KEYBOARD ? SEARCH_PREVIEWS : SEARCH_RESULTS;
    if (!organicmaps_results(map->engine, places, limit, completions, SEARCH_PREVIEWS, &status)) {
        map->searching = FALSE;
        map->failed = TRUE;
        clear_search_results(map);
        map->revision++;
        return;
    }

    if (map->search_stale && !status.count && !status.suggestions && !status.done)
        return;

    if (map->search_stale)
        clear_search_results(map);

    map->count = status.count;
    map->suggestions = map->mode == KEYBOARD || !map->count ? status.suggestions : 0;
    memcpy(map->places, places, map->count * sizeof places[0]);
    memcpy(map->completions, completions, map->suggestions * sizeof completions[0]);
    map->search_offset = MIN(map->search_offset, MAX(0, map->count - 1) / SEARCH_ROWS * SEARCH_ROWS);
    map->search_building_only = status.building_only;
    map->failed = status.failed;
    map->searching = !status.done;
    map->revision++;
}

static void
changed(OrganicMapsEngine *engine, unsigned events, void *data)
{
    Map *map = data;

    if ((events & OM_EVENT_VIEWPORT) && map->recenter_until)
        map->recenter_changed_at = g_get_monotonic_time();

    if (events & OM_EVENT_SPEED_CAMERA) {
        organicmaps_speed_camera(engine, &map->camera);
        map->revision++;
    }

    if (map->sheet && map->tab != OPTIONS && (events & (OM_EVENT_HISTORY | OM_EVENT_BOOKMARKS))) {
        load_sheet(map);
        map->revision++;
    }

    if (events & OM_EVENT_SETTINGS) {
        organicmaps_preferences(engine, &map->prefs);
        organicmaps_car_avoidances(engine, &map->avoid);
        map->revision++;
    }

    /* Defer frame readback until the map is visible. */
    if (events & OM_EVENT_FRAME)
        map->fresh = TRUE;

    if ((events & OM_EVENT_SEARCH) && map->searching)
        map->search_dirty = TRUE;

    if (events & (OM_EVENT_ROUTE | OM_EVENT_GUIDANCE))
        route_changed(map, events & OM_EVENT_ROUTE);

    if ((events & OM_EVENT_STORAGE) && map->no_regions)
        check_local_maps(map);

    gint64 now = g_get_monotonic_time();
    if (events & OM_EVENT_VIEWPORT) {
        map->coverage_idle_at = now + COVERAGE_SETTLE;
        schedule_coverage(map, now + 200 * G_TIME_SPAN_MILLISECOND);
    }
    if (events & OM_EVENT_STORAGE)
        schedule_coverage(map, now);
}

static void
start(Map *map, gboolean light)
{
    g_autofree char *writable = g_build_filename(g_get_user_data_dir(), "headunit-server", "maps", NULL);

    map->started = TRUE;
    map->revision++;

    if (g_mkdir_with_parents(writable, 0700) < 0) {
        g_strlcpy(map->failure, "Cannot open map storage", sizeof map->failure);
        return;
    }

    map->engine = organicmaps_create("/usr/share/organicmaps/data", writable);
    if (!map->engine) {
        g_warning("Organic Maps: %s", organicmaps_error());
        g_strlcpy(map->failure, "Check the Organic Maps data installation", sizeof map->failure);
        return;
    }

    map->frame = cairo_image_surface_create(CAIRO_FORMAT_RGB24, SHELL_WIDTH, DASHBOARD_HEIGHT);
    if (cairo_surface_status(map->frame) != CAIRO_STATUS_SUCCESS ||
        !organicmaps_set_callback(map->engine, changed, map) ||
        !organicmaps_display(map->engine, SHELL_WIDTH, DASHBOARD_HEIGHT, 1.5)) {
        g_warning("Map display: %s", organicmaps_error());
        g_strlcpy(map->failure, "Map display unavailable", sizeof map->failure);
        g_clear_pointer(&map->engine, organicmaps_destroy);
        return;
    }

    check_local_maps(map);
    map->coverage_at = g_get_monotonic_time() + 500000;
    organicmaps_preferences(map->engine, &map->prefs);
    organicmaps_car_avoidances(map->engine, &map->avoid);
    organicmaps_set_auto_zoom(map->engine, map->prefs.auto_zoom);
    map_style(map, light, FALSE);
}

static void
location(Map *map, const LocationInfo *info)
{
    gboolean stale = info->status != LOCATION_READY;
    if (stale && map->located) {
        if (!map->stale) {
            map->stale = TRUE;
            map->fix.speed = -1;
            map->fix.bearing = -1;
            map->revision++;
        }

        return;
    }

    if ((info->status != LOCATION_READY && info->status != LOCATION_STALE) ||
        !isfinite(info->latitude) || !isfinite(info->longitude) ||
        fabs(info->latitude) > 90 || fabs(info->longitude) > 180)
        return;

    /* The shell renders more often than GeoClue provides new fixes. */
    if (map->located && !map->stale && map->fix.timestamp == info->timestamp &&
        map->fix.position.latitude == info->latitude && map->fix.position.longitude == info->longitude)
        return;

    OrganicMapsFix fix = {
        {
            info->latitude,
            info->longitude
        },
        info->timestamp,
        info->accuracy,
        info->speed_mps,
        info->bearing
    };

    if (!organicmaps_location(map->engine, &fix))
        return;

    map->fix = fix;
    map->located = TRUE;
    map->stale = stale;

    check_region(map, g_get_monotonic_time());

    if (info->bearing >= 0)
        organicmaps_compass(map->engine, info->bearing);

    /* don't interrupt a recenter with a new camera command. */
    if (map->centered && map->mode == BROWSE && !map->recenter_until)
        organicmaps_center(map->engine, map->fix.position, RECENTER_ZOOM, FALSE);

    map->revision++;
}

static void
pin(Map *map, const OrganicMapsPlace *place)
{
    map->manual = FALSE;
    map->choosing_start = FALSE;
    map->destination = *place;
    map->resume_guidance = FALSE;
    map->recenter_until = 0;
    map->centered = FALSE;
    map->status[0] = 0;
    map->mode = PIN;
    organicmaps_marker(map->engine, &place->position);
    organicmaps_center(map->engine, place->position, 16, TRUE);
}

static void
save_place(Map *map, int tab)
{
    OrganicMapsGroup category = { 0 };
    uint64_t id;
    int ready = 0;
    OrganicMapsImport status;
    organicmaps_bookmarks_status(map->engine, &ready, &status);
    if (!ready) {
        g_strlcpy(map->status, "Bookmarks still loading", sizeof map->status);
        return;
    }

    if (group(map, tab, &category)) {
        for (size_t i = 0; i < category.bookmarks; i++) {
            OrganicMapsBookmark item;
            if (organicmaps_bookmark(map->engine, category.id, i, &item) &&
                fabs(item.position.latitude - map->destination.position.latitude) < 0.00001 &&
                fabs(item.position.longitude - map->destination.position.longitude) < 0.00001) {
                g_strlcpy(map->status, "Already saved", sizeof map->status);
                return;
            }
        }
    } else if (!organicmaps_group_create(map->engine, tabs[tab], &category.id)) {
        g_strlcpy(map->status, "Cannot create folder", sizeof map->status);
        return;
    }

    if (organicmaps_bookmark_add(map->engine, category.id, map->destination.position,
                                 map->destination.name, &id))
        g_snprintf(map->status, sizeof map->status, "Saved to %s", tabs[tab]);
    else
        g_strlcpy(map->status, "Cannot save place", sizeof map->status);
}

static void
sheet_tap(Map *map, int x, int y)
{
    if (x < 0 || x >= 800)
        return;

    if (y < 110) {
        if (x >= 720) {
            map->sheet = FALSE;
            return;
        }

        if (map->tab == OPTIONS || x % SHEET_TAB_WIDTH >= SHEET_TAB_WIDTH - 8)
            return;
        map->tab = x / SHEET_TAB_WIDTH;
        map->offset = 0;
    } else if (map->tab == OPTIONS) {
        if (y >= OPTION_CREDITS_Y && y < OPTION_CREDITS_Y + 50) {
            if (x < 394 || x >= 406)
                open_credit(x >= 406);
        } else if (y >= OPTION_ZOOM_Y && y < OPTION_ZOOM_Y + 68) {
            if (organicmaps_set_auto_zoom(map->engine, !map->prefs.auto_zoom))
                map->prefs.auto_zoom = !map->prefs.auto_zoom;
        } else if (y >= OPTION_CAMERA_Y && y < OPTION_CAMERA_Y + 68) {
            OrganicMapsSpeedMode mode = map->prefs.speed_mode == OM_SPEED_AUTO ? OM_SPEED_ALWAYS :
                                        map->prefs.speed_mode == OM_SPEED_ALWAYS ? OM_SPEED_NEVER : OM_SPEED_AUTO;
            if (organicmaps_set_speed_mode(map->engine, mode))
                map->prefs.speed_mode = mode;
        } else if (y >= OPTION_UNITS_Y && y < OPTION_UNITS_Y + 68) {
            OrganicMapsUnits units = map->prefs.units == OM_METRIC ? OM_IMPERIAL : OM_METRIC;
            if (organicmaps_set_units(map->engine, units))
                map->prefs.units = units;
        }

        return;
    } else if (y >= 510) {
        if (x < 200 && map->offset)
            map->offset -= ROWS;
        else if (x >= 600 && map->offset + ROWS < map->total)
            map->offset += ROWS;
        else if (x >= 240 && x < 560 && map->tab == HISTORY)
            organicmaps_history_clear(map->engine);
    } else if (y >= 120) {
        int row = (y - 120) / 96;
        if (row >= map->rows)
            return;

        OrganicMapsPlace *item = &map->items[row];
        if (map->tab == HISTORY) {
            g_strlcpy(map->query, item->name, sizeof map->query);
            map->sheet = FALSE;
            search(map, TRUE);
        } else if (x >= 700) {
            organicmaps_bookmark_delete(map->engine, map->ids[row]);
        } else {
            map->sheet = FALSE;
            pin(map, item);
        }
    }

    if (map->sheet)
        load_sheet(map);
}

static void
plan(Map *map, OrganicMapsCoordinate start, gboolean manual, gboolean resume)
{
    map->route_start = start;
    map->manual = manual;
    map->resume_guidance = resume;
    map->choosing_start = FALSE;
    map->mode = PIN;
    OrganicMapsCoordinate points[] = {
        start,
        map->destination.position
    };

    map->overview = FALSE;
    map->recenter_until = 0;
    map->avoid_open = FALSE;
    map->nav = (Navigation) { 0 };
    map->camera = (OrganicMapsSpeedCamera) { 0 };
    clear_routes(map);

    if (organicmaps_route(map->engine, points, G_N_ELEMENTS(points), OM_CAR, map->avoid)) {
        map->mode = resume ? GUIDANCE : BUILDING;
        map->nav.rebuilding = resume;
        g_strlcpy(map->status, resume ? "Rerouting..." : "Finding route...", sizeof map->status);
    } else {
        g_strlcpy(map->status, "Could not plan route", sizeof map->status);
    }
}

static void
choose(Map *map, const OrganicMapsPlace *place)
{
    if (map->choosing_start)
        plan(map, place->position, TRUE, FALSE);
    else
        pin(map, place);
}

static int
preview_completions(const Map *map)
{
    return MIN(map->suggestions, SEARCH_PREVIEWS - MIN(map->count, SEARCH_PREVIEWS - 1));
}

static int
preview_count(const Map *map)
{
    return MIN(SEARCH_PREVIEWS, map->count + preview_completions(map));
}

static cairo_rectangle_int_t
preview_rect(int index)
{
    return (cairo_rectangle_int_t) { index * 268 + 2, 115, 258, 64 };
}

static cairo_rectangle_int_t
search_row(int index)
{
    return (cairo_rectangle_int_t) { 0, SEARCH_ROW_Y + index * SEARCH_ROW_STEP, 800, 86 };
}

static cairo_rectangle_int_t
search_key(int index)
{
    return (cairo_rectangle_int_t) { (index % 10) * 80 + 4, 196 + index / 10 * 80, 72, 68 };
}

static cairo_rectangle_int_t
extra_key(int index)
{
    return (cairo_rectangle_int_t) {
        SEARCH_EXTRA_X + index * SEARCH_EXTRA_STEP, SEARCH_FOOTER_Y, SEARCH_EXTRA_WIDTH, 68
    };
}

static void
complete_query(Map *map, int index)
{
    g_strlcpy(map->query, map->completions[index].query, sizeof map->query);
    map->mode = KEYBOARD;
    schedule_search(map);
}

static void
select_place(Map *map, int index)
{
    OrganicMapsPlace place = map->places[index];
    if (map->mode == KEYBOARD)
        organicmaps_history_add(map->engine, NULL, map->query);

    cancel_query(map);
    choose(map, &place);
}

static void
keyboard(Map *map, int x, int y, int width)
{
    x -= (width - 800) / 2;
    if (x < 0 || x >= 800)
        return;

    if (contains((cairo_rectangle_int_t) { 716, 32, 80, 68 }, x, y)) {
        cancel_query(map);
        map->mode = map->choosing_start ? PIN : BROWSE;
        map->choosing_start = FALSE;
        return;
    }

    if (map->mode == PLACES) {
        if (contains((cairo_rectangle_int_t) { 0, 28, 702, 78 }, x, y)) {
            map->mode = KEYBOARD;
            schedule_search(map);
            return;
        }

        if (map->search_stale)
            return;

        if (contains((cairo_rectangle_int_t) { 0, SEARCH_FOOTER_Y, 160, 68 }, x, y)) {
            if (map->search_offset)
                map->search_offset -= SEARCH_ROWS;
            return;
        }

        if (contains((cairo_rectangle_int_t) { 640, SEARCH_FOOTER_Y, 160, 68 }, x, y)) {
            if (map->search_offset + SEARCH_ROWS < map->count)
                map->search_offset += SEARCH_ROWS;
            return;
        }

        for (int i = 0; i < SEARCH_ROWS; i++) {
            if (!contains(search_row(i), x, y))
                continue;

            int index = map->search_offset + i;
            if (index < map->count) {
                select_place(map, index);
                return;
            }

            if (!map->count && i < map->suggestions) {
                complete_query(map, i);
                return;
            }

            break;
        }

        if (!map->count && !map->suggestions && !map->searching &&
            y >= 190 && y < SEARCH_FOOTER_Y) {
            map->mode = KEYBOARD;
            schedule_search(map);
        }

        return;
    }

    if (y < 190) {
        if (!map->search_stale) {
            int completions = preview_completions(map);
            for (int i = 0; i < preview_count(map); i++) {
                if (!contains(preview_rect(i), x, y))
                    continue;

                if (i < completions)
                    complete_query(map, i);
                else
                    select_place(map, i - completions);
                break;
            }
        }
        return;
    }

    char key = 0;
    for (size_t i = 0; i < sizeof keys - 1; i++)
        if (contains(search_key(i), x, y))
            key = keys[i];

    for (size_t i = 0; i < sizeof extra_keys - 1; i++)
        if (contains(extra_key(i), x, y))
            key = extra_keys[i];

    size_t n = strlen(map->query);
    if (contains((cairo_rectangle_int_t) { 4, SEARCH_FOOTER_Y, SEARCH_SPACE_WIDTH, 68 }, x, y)) {
        if (n && map->query[n - 1] != ' ')
            key = ' ';
    } else if (contains((cairo_rectangle_int_t) { SEARCH_BACKSPACE_X, SEARCH_FOOTER_Y, 104, 68 }, x, y)) {
        if (!n)
            return;

        *g_utf8_find_prev_char(map->query, map->query + n) = 0;
        schedule_search(map);
        return;
    } else if (contains((cairo_rectangle_int_t) { SEARCH_SUBMIT_X, SEARCH_FOOTER_Y, 112, 68 }, x, y)) {
        search(map, TRUE);
        return;
    }

    if (key && n + 1 < sizeof map->query) {
        map->query[n] = key;
        map->query[n + 1] = 0;
        schedule_search(map);
    }
}

static void
recenter(Map *map)
{
    int zoom = map->mode == GUIDANCE && map->perspective ? PERSPECTIVE_ZOOM : RECENTER_ZOOM;
    if (!map->located ||
        !organicmaps_center(map->engine, map->fix.position, zoom, TRUE))
        return;

    gint64 now = g_get_monotonic_time();
    map->overview = FALSE;
    map->centered = map->mode != GUIDANCE;
    map->recenter_target = map->fix.position;
    map->recenter_zoom = zoom;
    map->recenter_mode = map->mode;
    map->recenter_changed_at = now;
    map->recenter_until = now + RECENTER_TIMEOUT;
    map->recenter_finishing = FALSE;
    map->revision++;
}

static gboolean
recenter_settled(const Map *map, gint64 now)
{
    if (now - map->recenter_changed_at < RECENTER_SETTLE)
        return FALSE;

    OrganicMapsCamera camera;
    if (!organicmaps_camera(map->engine, &camera) || camera.zoom != map->recenter_zoom)
        return FALSE;

    return organicmaps_distance(camera.center.latitude, camera.center.longitude,
                                map->recenter_target.latitude, map->recenter_target.longitude) <= RECENTER_TOLERANCE_M;
}

static void
finish_recenter(Map *map, gint64 now)
{
    if (!map->recenter_until)
        return;

    if (map->mode != map->recenter_mode) {
        map->recenter_until = 0;
        return;
    }

    if (now < map->recenter_until && !recenter_settled(map, now))
        return;

    if (!map->recenter_finishing) {
        /*
         * The animation either settled or timed out. Commit the newest GPS
         * position before resuming normal following.
         */
        if (organicmaps_center(map->engine, map->fix.position, map->recenter_zoom, FALSE) && map->mode == GUIDANCE) {
            map->recenter_target = map->fix.position;
            map->recenter_changed_at = now;
            map->recenter_until = now + RECENTER_FINAL_TIMEOUT;
            map->recenter_finishing = TRUE;
            return;
        }
    }

    map->recenter_until = 0;
    if (map->mode == GUIDANCE) {
        update_view(map, map->light);
        map->centered = organicmaps_tracking(map->engine, TRUE);
    }
    map->revision++;
}

static void
toggle_perspective(Map *map)
{
    set_perspective(map, !map->perspective);

    if (map->perspective && map->located && map->mode == GUIDANCE) {
        OrganicMapsCamera camera;
        if (!map->centered || map->overview ||
            (organicmaps_camera(map->engine, &camera) && camera.zoom < PERSPECTIVE_ZOOM))
            recenter(map);
    }

    update_view(map, map->light);
}

static double
mercator_y(double latitude)
{
    return asinh(tan(CLAMP(latitude, -85.05112878, 85.05112878) * G_PI / 180.0)) * 180.0 / G_PI;
}

static void
route_overview(Map *map, int width)
{
    if (map->overview && map->located) {
        recenter(map);
        return;
    }

    OrganicMapsRoute route;
    if (!organicmaps_route_status(map->engine, &route) || !route.ready || !route.points)
        return;

    /* Sample the route in Mercator coordinates to bound the work on long routes. */
    size_t samples = MIN(route.points, OVERVIEW_SAMPLES);
    double min_x = 0, max_x = 0, min_y = 0, max_y = 0, previous = 0;

    for (size_t i = 0; i < samples; i++) {
        size_t index = samples == 1 ? 0 : (size_t)((double)i * (route.points - 1) / (samples - 1));
        OrganicMapsCoordinate point;
        if (!organicmaps_route_point(map->engine, index, &point))
            return;

        double x = point.longitude;
        double y = mercator_y(point.latitude);
        if (i) {
            /* Unwrap longitude so routes crossing the date line remain contiguous. */
            x = previous + remainder(x - previous, 360.0);
            min_x = MIN(min_x, x);
            max_x = MAX(max_x, x);
            min_y = MIN(min_y, y);
            max_y = MAX(max_y, y);
        } else {
            min_x = max_x = x;
            min_y = max_y = y;
        }

        previous = x;
    }

    /* Fit the padded diagonal into the area left by the navigation controls. */
    double span = MAX(0.00001, 1.1 * hypot(max_x - min_x, max_y - min_y));
    double available = MAX(1, MIN(width - 2 * (CONTROL_WIDTH + MAP_MARGIN + ROW_GAP),
                                  DASHBOARD_HEIGHT - 2 * (NAV_BANNER_HEIGHT + NAV_LANES_HEIGHT + MAP_MARGIN)));
    double scale = log2(360.0 * available / (512.0 * span));

    OrganicMapsCamera camera;
    OrganicMapsCoordinate a, b;
    OrganicMapsPoint left = {
        SHELL_WIDTH / 2 - 100,
        DASHBOARD_HEIGHT / 2
    };

    OrganicMapsPoint right = {
        SHELL_WIDTH / 2 + 100,
        DASHBOARD_HEIGHT / 2
    };

    if (!map->perspective_active && organicmaps_camera(map->engine, &camera) &&
        organicmaps_coordinate(map->engine, left, &a) &&
        organicmaps_coordinate(map->engine, right, &b)) {
        double distance = hypot(remainder(b.longitude - a.longitude, 360.0),
                                mercator_y(b.latitude) - mercator_y(a.latitude));
        if (distance > 0 && isfinite(distance))
            scale = camera.zoom + log2(distance * available / (200.0 * span));
    }

    OrganicMapsCoordinate center = {
        atan(sinh((min_y + max_y) * G_PI / 360.0)) * 180.0 / G_PI,
        remainder((min_x + max_x) / 2, 360.0)
    };

    int zoom_level = (int)CLAMP(floor(scale), 1, 20);
    map_style(map, map->light, FALSE);
    if (organicmaps_center(map->engine, center, zoom_level, TRUE)) {
        map->recenter_until = 0;
        map->centered = FALSE;
        map->overview = TRUE;
        map->revision++;
    }
}

static void
zoom(Map *map, double factor, gboolean animate)
{
    if (map->mode == GUIDANCE && map->centered) {
        if (!organicmaps_tracking(map->engine, FALSE))
            return;

        map->centered = FALSE;
        map->revision++;
    }

    if (organicmaps_zoom(map->engine, factor, animate)) {
        map->recenter_until = 0;
        if (map->centered || map->overview) {
            map->centered = FALSE;
            map->overview = FALSE;
            map->revision++;
        }
    }
}

static gboolean
panel(Map *map, int x, int y, int width)
{
    PanelLayout layout = panel_layout(map, width);
    if (!contains(layout.body, x, y))
        return FALSE;

    if (contains(layout.overview, x, y)) {
        route_overview(map, width);
        return TRUE;
    }

    if (contains(layout.avoidance, x, y)) {
        if (avoidance_available(map)) {
            map->avoid_open = TRUE;
            map->avoid_draft = map->avoid;
            map->avoid_error[0] = 0;
            map->routes_open = FALSE;
        }
        return TRUE;
    }

    gboolean action = contains(layout.action, x, y);
    if (contains(layout.close, x, y) || (map->mode == GUIDANCE && action)) {
        organicmaps_stop(map->engine);
        organicmaps_marker(map->engine, NULL);
        map->mode = BROWSE;
        map->recenter_until = 0;
        map->status[0] = 0;
        map->manual = FALSE;
        map->resume_guidance = FALSE;
        map->avoid_open = FALSE;
        map->nav = (Navigation) { 0 };
        clear_routes(map);
        map->destination = (OrganicMapsPlace) { 0 };
        map->overview = FALSE;
        return TRUE;
    }

    if (!action || map->mode == BUILDING) {
        if (routes_available(map)) {
            map->routes_open = !map->routes_open;
            map->route_error = FALSE;
            if (map->routes_open)
                refresh_routes(map);
        }
        return TRUE;
    }

    map->routes_open = FALSE;

    if (map->mode == PIN) {
        if (map->resume_guidance && !map->located)
            g_strlcpy(map->status, "Waiting for GPS position", sizeof map->status);
        else if (map->located)
            plan(map, map->fix.position, FALSE, map->resume_guidance);
        else
            begin_query(map, TRUE);
    } else if (map->mode == PREVIEW && (map->manual || !map->located)) {
        /* A preview from a manually chosen start cannot be followed as live guidance. */
        organicmaps_stop(map->engine);
        map->manual = FALSE;
        clear_routes(map);
        begin_query(map, TRUE);
    } else if (map->mode == PREVIEW) {
        if (follow_route(map)) {
            map->overview = FALSE;
            map->mode = GUIDANCE;
            map->recenter_until = 0;
            map->centered = TRUE;
            navigation_update(&map->nav, map->engine, FALSE);
            refresh_routes(map);
            map->status[0] = 0;
        } else {
            g_strlcpy(map->status, "Could not start guidance", sizeof map->status);
        }
    }

    return TRUE;
}

static gboolean
routes_tap(Map *map, int x, int y, int width)
{
    if (!map->routes_open)
        return FALSE;

    if (contains(routes_rect(map, width), x, y)) {
        if (map->routes_progress < 1)
            return TRUE;

        for (size_t i = 0; i < map->route_count; i++) {
            if (!contains(route_row(map, width, i), x, y))
                continue;

            OrganicMapsAlternative selected = map->routes[i];
            if (selected.active) {
                map->routes_open = FALSE;
            } else if (organicmaps_alternative(map->engine, selected.route_id, selected.index)) {
                map->routes_open = FALSE;
                map->route_error = FALSE;
                route_changed(map, TRUE);
            } else {
                map->route_error = TRUE;
                refresh_routes(map);
            }
            break;
        }

        return TRUE;
    }

    map->routes_open = FALSE;
    PanelLayout layout = panel_layout(map, width);
    if (contains(layout.action, x, y) || contains(layout.close, x, y) ||
        contains(layout.avoidance, x, y) || contains(layout.overview, x, y))
        return FALSE;

    return TRUE;
}

static void
avoidance_tap(Map *map, int x, int y, int width)
{
    if (!contains(avoidance_rect(map, width), x, y) ||
        contains(avoidance_button(map, width, FALSE), x, y)) {
        map->avoid_open = FALSE;
        return;
    }

    for (size_t i = 0; i < G_N_ELEMENTS(exclusions); i++) {
        if (contains(avoidance_row(map, width, i), x, y)) {
            map->avoid_draft ^= exclusions[i];
            map->avoid_error[0] = 0;
            return;
        }
    }

    if (!contains(avoidance_button(map, width, TRUE), x, y))
        return;

    if (map->avoid_draft == map->avoid) {
        map->avoid_open = FALSE;
        return;
    }

    if (!avoidance_available(map)) {
        map->avoid_open = FALSE;
        return;
    }

    gboolean guiding = map->mode == GUIDANCE || map->resume_guidance;
    if (guiding && !map->located) {
        g_strlcpy(map->avoid_error, "Waiting for GPS position", sizeof map->avoid_error);
        return;
    }

    if (!organicmaps_set_car_avoidances(map->engine, map->avoid_draft)) {
        g_strlcpy(map->avoid_error, "Could not save avoidances", sizeof map->avoid_error);
        return;
    }

    map->avoid = map->avoid_draft;
    map->avoid_open = FALSE;
    if (guiding || map->mode == PREVIEW) {
        OrganicMapsCoordinate start = !map->manual && map->located ?
                                      map->fix.position : map->route_start;
        plan(map, start, map->manual, guiding);
    }
}

static void
tap(Map *map, int x, int y, int width)
{
    if (map->avoid_open) {
        avoidance_tap(map, x, y, width);
        return;
    }

    if (map->nav.open) {
        navigation_tap(&map->nav, map->engine, x - (width - 800) / 2, y);
        return;
    }

    if (map->sheet) {
        sheet_tap(map, x - (width - 800) / 2, y);
        return;
    }

    if (map->mode >= KEYBOARD && map->mode <= PLACES) {
        keyboard(map, x, y, width);
        return;
    }

    if (routes_tap(map, x, y, width))
        return;

    cairo_rectangle_int_t credit = credit_rect(map, width);
    if (contains(credit, x, y)) {
        open_credit(x >= credit.x + CREDIT_SPLIT);
        return;
    }

    if (map->coverage[0] && coverage_available(map) &&
        contains(coverage_rect(map, width), x, y)) {
        OrganicMapsCamera camera;
        if (organicmaps_camera(map->engine, &camera) &&
            organicmaps_center(map->engine, camera.center, COVERAGE_ZOOM, TRUE)) {
            map->recenter_until = 0;
            map->centered = FALSE;
            map->overview = FALSE;
        }

        return;
    }

    if ((map->mode == PREVIEW && y >= 20 && y < 88 && x >= 20 && x < 250) ||
        (map->mode == GUIDANCE && !map->nav.rebuilding && navigation_banner_hit(x, y))) {
        map->nav.open = TRUE;
        map->nav.offset = 0;
        navigation_update(&map->nav, map->engine, FALSE);
        return;
    }

    if (map->mode == PIN) {
        if (contains(pin_button_rect(0), x, y)) {
            save_place(map, BOOKMARKS);
            return;
        }

        if (contains(pin_button_rect(1), x, y)) {
            save_place(map, FAVOURITES);
            return;
        }
    }

    if (map->mode == GUIDANCE && contains(perspective_rect(), x, y)) {
        toggle_perspective(map);
        return;
    }

    if (map->mode >= PIN && panel(map, x, y, width))
        return;

    int control = control_at(x, y);
    if (control >= 0) {
        if (control < 2)
            zoom(map, control == 0 ? 2.0 : 0.5, TRUE);
        else
            recenter(map);
        return;
    }

    if (speed_visible(map) && contains(speed_rect(width), x, y))
        return;

    gboolean picking = map->mode == PIN && !map->located;
    if (map->mode != BROWSE && !picking)
        return;

    if (!picking && y >= 20 && y < 20 + CONTROL_HEIGHT && x >= 20 && x < 20 + 2 * 88 + CONTROL_WIDTH) {
        int icon = (x - 20) / 88;
        if ((x - 20) % 88 >= CONTROL_WIDTH)
            return;

        if (!icon) {
            begin_query(map, FALSE);
        } else {
            map->sheet = TRUE;
            map->tab = icon == 1 ? HISTORY : OPTIONS;
            if (map->tab == HISTORY) {
                map->offset = 0;
                load_sheet(map);
            }
        }

        return;
    }

    OrganicMapsPlace place = { 0 };
    /* The split screen map is a centered crop of the full width engine frame. */
    OrganicMapsPoint pixel = {
        x + (SHELL_WIDTH - width) / 2,
        y
    };

    if (organicmaps_coordinate(map->engine, pixel, &place.position)) {
        if (picking) {
            plan(map, place.position, TRUE, FALSE);
        } else {
            organicmaps_address(map->engine, place.position, place.address, sizeof place.address);
            g_snprintf(place.name, sizeof place.name, "%.5f, %.5f",
                       place.position.latitude, place.position.longitude);
            pin(map, &place);
        }
    }
}

static gboolean
can_move(const Map *map)
{
    return !map->sheet && !map->nav.open && !map->routes_open && !map->avoid_open &&
           (map->mode == BROWSE || map->mode >= PIN);
}

static gboolean
pan_start(const Map *map, int x, int y, int width)
{
    if (!can_move(map) || control_at(x, y) >= 0 ||
        (map->mode == GUIDANCE && contains(perspective_rect(), x, y)))
        return FALSE;

    if (map->mode >= PIN && contains(panel_layout(map, width).body, x, y))
        return FALSE;

    if (contains(credit_rect(map, width), x, y) ||
        (speed_visible(map) && contains(speed_rect(width), x, y)))
        return FALSE;

    if (map->coverage[0] && coverage_available(map) &&
        contains(coverage_rect(map, width), x, y))
        return FALSE;

    if (map->mode == BROWSE) {
        if (y >= 12 && y < 100 && x >= 12 && x < 276)
            return FALSE;
    } else if (map->mode == PIN &&
               (contains(pin_button_rect(0), x, y) || contains(pin_button_rect(1), x, y))) {
        return FALSE;
    } else if (map->mode == PREVIEW && y < 100 && x < 250) {
        return FALSE;
    } else if (map->mode == GUIDANCE) {
        if (navigation_banner_hit(x, y) ||
            navigation_lanes_hit(&map->nav, x, y))
            return FALSE;
        if (map->camera.visible && map->located && !map->stale &&
            contains((cairo_rectangle_int_t) {
                20,
                navigation_warning_y(&map->nav),
                370,
                68
            }, x, y))
            return FALSE;
        if (map->located && !map->stale && !map->nav.rebuilding && map->nav.guide.speed_limit_mps > 0 &&
            contains(limit_rect(width), x, y))
            return FALSE;
    }

    return y < DASHBOARD_HEIGHT;
}

static void
input(Map *map, const MapTouch *event)
{
    if (map->overlay_at) {
        map->pressed = FALSE;
        return;
    }

    if (event->scale > 0) {
        map->pressed = FALSE;
        if (can_move(map))
            zoom(map, event->scale, FALSE);
        return;
    }

    int x = event->x, y = event->y;

    if (event->action == HEADUNIT_TOUCH_DOWN) {
        map->pressed = TRUE;
        map->dragged = FALSE;
        map->pan_allowed = pan_start(map, x, y, event->width);
        map->start_x = map->last_x = x;
        map->start_y = map->last_y = y;
        return;
    }

    if (!map->pressed)
        return;

    /* Allow small finger movements without turning a tap into a pan. */
    if (ABS(x - map->start_x) > 10 || ABS(y - map->start_y) > 10)
        map->dragged = TRUE;

    if (event->action == HEADUNIT_TOUCH_UP) {
        map->pressed = FALSE;
        if (!map->dragged && x >= 0 && x < event->width && y >= 0 && y < DASHBOARD_HEIGHT) {
            tap(map, x, y, event->width);
            map->revision++;
        }
    } else if (map->pan_allowed && map->dragged && can_move(map) &&
               x >= 0 && y >= 0 && x < event->width && y < DASHBOARD_HEIGHT) {
        /* Pan the viewport opposite to the finger movement. */
        if (organicmaps_pan(map->engine, map->last_x - x, map->last_y - y)) {
            map->recenter_until = 0;
            if (map->centered || map->overview) {
                map->centered = FALSE;
                map->overview = FALSE;
                map->revision++;
            }
        }

        map->last_x = x;
        map->last_y = y;
    }
}

static int
overlay_kind(const Map *map)
{
    if (map->nav.open)
        return 1;
    if (map->sheet)
        return 2 + map->tab;
    if (map->mode == KEYBOARD)
        return 6;
    if (map->mode == PLACES)
        return 7;
    if (map->avoid_open)
        return 8;

    return 0;
}

static void
routes_animation_update(Map *map, gint64 now, gboolean visible)
{
    double progress = map->routes_progress;

    if (!visible || !routes_available(map) || overlay_kind(map)) {
        map->routes_open = FALSE;
        map->routes_progress = 0;
        map->routes_animation_at = 0;
    } else {
        double target = map->routes_open ? 1 : 0;
        if (progress != target) {
            if (map->routes_animation_at) {
                double step = (double)(now - map->routes_animation_at) / ROUTE_MENU_DURATION;
                map->routes_progress = CLAMP(progress + (map->routes_open ? step : -step), 0, 1);
            }
            map->routes_animation_at = map->routes_progress == target ? 0 : now;
        } else {
            map->routes_animation_at = 0;
        }
    }

    if (progress != map->routes_progress)
        map->revision++;
}

static void
overlay_update(Map *map, gint64 now, gboolean visible)
{
    int kind = overlay_kind(map);

    if (kind != map->overlay_kind) {
        /* Keep the old overlay available until its exit animation has finished. */
        g_clear_pointer(&map->overlay_previous, g_free);
        map->overlay_previous = map->overlay_snapshot;
        map->overlay_snapshot = NULL;
        map->overlay_kind = kind;
        map->overlay_at = now;
        map->overlay_progress = 0;
        map->pressed = FALSE;
        map->revision++;
    }

    if (map->overlay_at) {
        double progress = visible ? CLAMP((double)(now - map->overlay_at) / OVERLAY_DURATION, 0.0, 1.0) : 1;
        /* Each animation step invalidates the cached Cairo page. */
        if (progress != map->overlay_progress) {
            map->overlay_progress = progress;
            map->revision++;
        }

        if (progress >= 1) {
            map->overlay_at = 0;
            g_clear_pointer(&map->overlay_previous, g_free);
        }
    }

    if (kind && (!map->overlay_snapshot || map->overlay_revision != map->revision)) {
        if (!map->overlay_snapshot)
            map->overlay_snapshot = g_new(Map, 1);
        *map->overlay_snapshot = *map;
        map->overlay_revision = map->revision;
    }
}

Map *
map_new(void)
{
    Map *map = g_new0(Map, 1);
    map->input = g_async_queue_new_full(g_free);
    map->centered = TRUE;
    map->settings = headunit_settings("map-perspective");
    if (map->settings)
        map->perspective = g_settings_get_boolean(map->settings, "map-perspective");

    return map;
}

void
map_touch(Map *map, headunit_touch_action action, int x, int y, int width)
{
    MapTouch *event = g_new(MapTouch, 1);
    *event = (MapTouch) {
        action,
        x,
        y,
        width,
        0
    };

    g_async_queue_push(map->input, event);
}

void
map_pinch(Map *map, double scale)
{
    MapTouch *event = g_new0(MapTouch, 1);
    event->scale = scale;
    g_async_queue_push(map->input, event);
}

gboolean
map_navigating(const Map *map)
{
    return map->mode == GUIDANCE;
}

guint64
map_update(Map *map, const LocationInfo *info, gboolean visible, gboolean light, gboolean clock_12h)
{
    if (!map->started)
        start(map, light);

    if (map->engine) {
        if (visible && map->fresh)
            read_frame(map);

        location(map, info);
        gint64 now = g_get_monotonic_time();
        if (map->mode == KEYBOARD && map->search_at && now >= map->search_at)
            search(map, FALSE);
    }

    MapTouch *event;
    while ((event = g_async_queue_try_pop(map->input))) {
        if (visible && map->engine && map->serial)
            input(map, event);
        g_free(event);
    }

    if (!visible) {
        map->pressed = FALSE;
        if (map->avoid_open) {
            map->avoid_open = FALSE;
            map->revision++;
        }
        if (map->routes_open) {
            map->routes_open = FALSE;
            map->revision++;
        }
    }

    if (map->engine && map->searching && map->search_dirty && !map->pressed)
        read_search_results(map);

    finish_recenter(map, g_get_monotonic_time());
    if (map->engine)
        update_view(map, light);

    gint64 now = g_get_monotonic_time();
    if (visible && map->engine && map->coverage_at && now >= map->coverage_at)
        check_coverage(map, now);

    if (map->routes_open && !map->pressed && g_get_monotonic_time() >= map->routes_at)
        refresh_routes(map);

    if (map->mode == GUIDANCE || map->mode == PREVIEW) {
        /* Track arrival time by the displayed minute instead of updating it every frame. */
        gint64 minute = (g_get_real_time() / G_TIME_SPAN_SECOND + map->nav.guide.seconds) / 60;
        if (map->arrival_minute != minute || map->clock_12h != clock_12h) {
            map->arrival_minute = minute;
            map->clock_12h = clock_12h;
            map->revision++;
        }
    }

    routes_animation_update(map, now, visible);
    overlay_update(map, now, visible);

    return map->revision;
}

void
map_suspend(Map *map)
{
    g_clear_pointer(&map->engine, organicmaps_destroy);
    g_clear_pointer(&map->region_attempts, g_hash_table_unref);
    g_clear_pointer(&map->frame, cairo_surface_destroy);
    g_clear_pointer(&map->overlay_snapshot, g_free);
    g_clear_pointer(&map->overlay_previous, g_free);

    MapTouch *event;
    while ((event = g_async_queue_try_pop(map->input)))
        g_free(event);

    *map = (Map) {
        .input = map->input,
        .settings = map->settings,
        .perspective = map->perspective,
        .centered = TRUE,
        .revision = map->revision + 1
    };
}

void
map_free(Map *map)
{
    map_suspend(map);
    g_clear_object(&map->settings);
    g_async_queue_unref(map->input);
    g_free(map);
}

static void
label(cairo_t *cr, int x, int y, int width, int size, unsigned color, const char *value)
{
    if (width <= 0)
        return;

    cairo_save(cr);
    cairo_rectangle(cr, x, y - size - 2, width, size + 12);
    cairo_clip(cr);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                           size >= 25 ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);

    cairo_text_extents_t ext;
    cairo_text_extents(cr, value, &ext);
    g_autofree char *shortened = NULL;
    if (ext.x_advance > width || ext.x_bearing + ext.width > width) {
        size_t length = strlen(value);
        shortened = g_malloc(length + 4);
        memcpy(shortened, value, length + 1);
        char *end = shortened + length;
        while (end > shortened) {
            end = g_utf8_find_prev_char(shortened, end);
            if (!end)
                break;

            memcpy(end, "...", 4);
            cairo_text_extents(cr, shortened, &ext);
            if (ext.x_advance <= width && ext.x_bearing + ext.width <= width)
                break;
        }

        value = shortened;
    }

    text(cr, x, y, size, color, value, size >= 25);
    cairo_restore(cr);
}

static void
button(cairo_t *cr, int x, int y, int width, const char *title, unsigned bg, unsigned fg)
{
    rounded_rect(cr, x, y, width, 68, 30, bg);
    cairo_save(cr);
    cairo_rectangle(cr, x + 8, y, width - 16, 68);
    cairo_clip(cr);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 25);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, title, &ext);
    double size = ext.width > width - 16 ? MAX(14.0, 25.0 * (width - 16) / ext.width) : 25.0;
    center_text(cr, x + width / 2.0, y + 34, size, fg, title);
    cairo_restore(cr);
}

static void
map_symbol(cairo_t *cr, int x, int y, int icon, unsigned bg, unsigned fg)
{
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_new_path(cr);
    cairo_set_line_width(cr, 4);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    set_color(cr, fg);
    if (icon == ICON_SEARCH) {
        cairo_arc(cr, -4, -4, 12, 0, 2 * G_PI);
        cairo_move_to(cr, 5, 5);
        cairo_line_to(cr, 16, 16);
    } else if (icon == ICON_ZOOM_OUT || icon == ICON_OVERVIEW) {
        for (int dx = -1; dx <= 1; dx += 2) {
            for (int dy = -1; dy <= 1; dy += 2) {
                cairo_move_to(cr, dx * 7, dy * 17);
                cairo_line_to(cr, dx * 17, dy * 17);
                cairo_line_to(cr, dx * 17, dy * 7);
            }
        }

        if (icon == ICON_ZOOM_OUT) {
            cairo_move_to(cr, -7, 0);
            cairo_line_to(cr, 7, 0);
        } else {
            cairo_move_to(cr, -8, 8);
            cairo_line_to(cr, -8, 0);
            cairo_line_to(cr, 8, 0);
            cairo_line_to(cr, 8, -8);
        }
    } else if (icon == ICON_HISTORY) {
        cairo_arc(cr, 0, 0, 16, -G_PI * 0.875, G_PI * 0.8);
        cairo_move_to(cr, -15, -16);
        cairo_line_to(cr, -15, -6);
        cairo_line_to(cr, -5, -6);
        cairo_move_to(cr, 0, -8);
        cairo_line_to(cr, 0, 0);
        cairo_line_to(cr, 7, 4);
    } else if (icon == ICON_BOOKMARK) {
        cairo_move_to(cr, -12, -16);
        cairo_line_to(cr, 12, -16);
        cairo_line_to(cr, 12, 16);
        cairo_line_to(cr, 0, 8);
        cairo_line_to(cr, -12, 16);
        cairo_close_path(cr);
    } else if (icon == ICON_FAVOURITE) {
        cairo_move_to(cr, 0, 15);
        cairo_curve_to(cr, -4, 11, -17, 2, -17, -6);
        cairo_curve_to(cr, -17, -15, -6, -19, 0, -10);
        cairo_curve_to(cr, 6, -19, 17, -15, 17, -6);
        cairo_curve_to(cr, 17, 2, 4, 11, 0, 15);
        cairo_close_path(cr);
    } else if (icon == ICON_SETTINGS) {
        for (int i = -1; i <= 1; i++) {
            int cx = i ? -6 : 7;
            cairo_move_to(cr, -16, i * 12);
            cairo_line_to(cr, 16, i * 12);
            cairo_stroke(cr);
            cairo_arc(cr, cx, i * 12, 5, 0, 2 * G_PI);
            cairo_fill(cr);
        }
    } else if (icon == ICON_PLUS || icon == ICON_MINUS) {
        cairo_move_to(cr, -15, 0);
        cairo_line_to(cr, 15, 0);
        if (icon == ICON_PLUS) {
            cairo_move_to(cr, 0, -15);
            cairo_line_to(cr, 0, 15);
        }
    } else if (icon == ICON_LOCATION) {
        cairo_arc(cr, 0, 0, 14, 0, 2 * G_PI);
        cairo_stroke(cr);
        cairo_arc(cr, 0, 0, 6, 0, 2 * G_PI);
        cairo_fill(cr);
    } else if (icon == ICON_ROUTE) {
        cairo_arc(cr, -11, 11, 4, 0, 2 * G_PI);
        cairo_stroke(cr);
        cairo_move_to(cr, -11, 6);
        cairo_line_to(cr, -11, 0);
        cairo_curve_to(cr, -11, -5, -7, -5, 0, -5);
        cairo_line_to(cr, 9, -5);
        cairo_stroke(cr);
        cairo_arc(cr, 12, -10, 5, 0, 2 * G_PI);
    } else if (icon == ICON_START) {
        cairo_move_to(cr, -10, -13);
        cairo_line_to(cr, 13, 0);
        cairo_line_to(cr, -10, 13);
        cairo_close_path(cr);
        cairo_fill(cr);
    } else if (icon == ICON_STOP) {
        rounded_rect(cr, -11, -11, 22, 22, 3, fg);
    } else if (icon == ICON_CLOSE) {
        cairo_move_to(cr, -10, -10);
        cairo_line_to(cr, 10, 10);
        cairo_move_to(cr, -10, 10);
        cairo_line_to(cr, 10, -10);
    } else if (icon == ICON_POINT) {
        cairo_move_to(cr, 0, 14);
        cairo_curve_to(cr, -5, 8, -13, 1, -13, -5);
        cairo_curve_to(cr, -13, -20, 13, -20, 13, -5);
        cairo_curve_to(cr, 13, 1, 5, 8, 0, 14);
        cairo_close_path(cr);
        cairo_stroke(cr);
        cairo_arc(cr, 0, -6, 4, 0, 2 * G_PI);
        cairo_fill(cr);
    } else if (icon == ICON_WAIT) {
        for (int i = -1; i <= 1; i++) {
            cairo_arc(cr, i * 10, 0, 2.5, 0, 2 * G_PI);
            cairo_fill(cr);
        }
    } else if (icon == ICON_BACKSPACE) {
        cairo_move_to(cr, -7, -13);
        cairo_line_to(cr, 17, -13);
        cairo_line_to(cr, 17, 13);
        cairo_line_to(cr, -7, 13);
        cairo_line_to(cr, -20, 0);
        cairo_close_path(cr);
        cairo_move_to(cr, -1, -6);
        cairo_line_to(cr, 11, 6);
        cairo_move_to(cr, -1, 6);
        cairo_line_to(cr, 11, -6);
    } else if (icon == ICON_NO_LOCATION) {
        cairo_arc(cr, 0, 0, 12, 0, 2 * G_PI);
        for (int i = 0; i < 4; i++) {
            cairo_move_to(cr, 0, 12);
            cairo_line_to(cr, 0, 18);
            cairo_rotate(cr, G_PI_2);
        }
        cairo_stroke(cr);
        cairo_move_to(cr, -16, -16);
        cairo_line_to(cr, 16, 16);
        set_color(cr, bg);
        cairo_set_line_width(cr, 9);
        cairo_stroke_preserve(cr);
        set_color(cr, fg);
        cairo_set_line_width(cr, 4);
    }

    cairo_stroke(cr);
    cairo_restore(cr);
}

static void
symbol_button(cairo_t *cr, cairo_rectangle_int_t rect, int icon, unsigned bg, unsigned fg)
{
    rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, MIN(rect.height, rect.width) / 2.0, bg);
    map_symbol(cr, rect.x + rect.width / 2, rect.y + rect.height / 2, icon, bg, fg);
}

static void
draw_sheet(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
           unsigned fg, unsigned dim, unsigned accent)
{
    int left = (width - 800) / 2;
    rounded_rect(cr, left - 14, 12, 828, map->tab == OPTIONS ? OPTION_CREDITS_Y + 60 : 604, 34, card);
    if (map->tab == OPTIONS) {
        text(cr, left + 12, 76, 30, fg, "Options", TRUE);
    } else {
        for (int i = 0; i < OPTIONS; i++) {
            int x = left + i * SHEET_TAB_WIDTH;
            unsigned tab_bg = map->tab == i ? accent : bg;
            unsigned tab_fg = map->tab == i ? card : fg;
            int center = x + (SHEET_TAB_WIDTH - 8) / 2;
            rounded_rect(cr, x, 32, SHEET_TAB_WIDTH - 8, 68, 24, tab_bg);
            map_symbol(cr, center, 66, tab_icons[i], tab_bg, tab_fg);
        }
    }

    symbol_button(cr, (cairo_rectangle_int_t) {
        left + 720,
        32,
        80,
        68
    }, ICON_CLOSE, bg, fg);

    if (map->tab == OPTIONS) {
        button(cr, left, OPTION_ZOOM_Y, 800,
               map->prefs.auto_zoom ? "Automatic zoom on" : "Automatic zoom off", bg, fg);
        button(cr, left, OPTION_CAMERA_Y, 800, map->prefs.speed_mode == OM_SPEED_NEVER ?
               "Camera warnings off" : map->prefs.speed_mode == OM_SPEED_AUTO ?
               "Camera warnings automatic" : "Camera warnings on", bg, fg);
        button(cr, left, OPTION_UNITS_Y, 800, map->prefs.units == OM_IMPERIAL ?
               "Units: Imperial (mph, mi)" : "Units: Metric (km/h, km)", bg, fg);

        text(cr, left + 8, OPTION_CREDITS_Y - 15, 24, fg, "Credits", TRUE);
        rounded_rect(cr, left, OPTION_CREDITS_Y, 394, 50, 20, bg);
        rounded_rect(cr, left + 406, OPTION_CREDITS_Y, 394, 50, 20, bg);
        center_text(cr, left + 197, OPTION_CREDITS_Y + 25, 20, fg, "Map data © OpenStreetMap");
        center_text(cr, left + 603, OPTION_CREDITS_Y + 25, 20, fg, "Organic Maps");
        return;
    }

    if (!map->rows)
        center_text(cr, width / 2, 305, 26, dim, "No entries");

    for (int i = 0; i < map->rows; i++) {
        int y = 120 + i * 96;
        rounded_rect(cr, left, y, 800, 86, 24, bg);
        label(cr, left + 24, y + 52, map->tab == HISTORY ? 752 : 660, 25, fg, map->items[i].name);
        if (map->tab != HISTORY)
            symbol_button(cr, (cairo_rectangle_int_t) {
                left + 704,
                y + 9,
                86,
                68
            }, ICON_CLOSE, card, fg);
    }

    if (map->offset)
        button(cr, left, 520, 200, "Previous", bg, fg);
    if (map->total && map->tab == HISTORY)
        button(cr, left + 240, 520, 320, "Clear", bg, fg);
    if (map->offset + ROWS < map->total)
        button(cr, left + 600, 520, 200, "Next", bg, fg);
}

static void
draw_search(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
            unsigned fg, unsigned dim, unsigned accent)
{
    int left = (width - 800) / 2;
    rounded_rect(cr, left - 14, 12, 828, 604, 34, card);
    rounded_rect(cr, left, 28, 702, 78, 32, bg);

    /* Keep the end of a long query visible while typing an address. */
    const char *input = map->query;
    g_autofree char *shortened = NULL;
    if (*input) {
        cairo_save(cr);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 27);
        cairo_text_extents_t ext;
        cairo_text_extents(cr, input, &ext);
        while ((ext.x_advance > 650 || ext.x_bearing + ext.width > 650) && *input) {
            input = g_utf8_next_char(input);
            g_free(shortened);
            shortened = g_strconcat("...", input, NULL);
            cairo_text_extents(cr, shortened, &ext);
        }
        cairo_restore(cr);
    }

    const char *hint = map->choosing_start ? "Search for a starting point" : "Search for a destination";
    label(cr, left + 24, 78, 650, 27, *map->query ? fg : dim,
          shortened ? shortened : *map->query ? input : hint);

    symbol_button(cr, (cairo_rectangle_int_t) {
        left + 716,
        32,
        80,
        68
    }, ICON_CLOSE, bg, fg);

    unsigned result_fg = map->search_stale ? dim : fg;
    unsigned completion_fg = map->search_stale ? dim : accent;

    if (map->mode == KEYBOARD) {
        int completions = preview_completions(map);
        for (int i = 0; i < preview_count(map); i++) {
            cairo_rectangle_int_t rect = preview_rect(i);
            rect.x += left;
            rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, 20, bg);
            if (i < completions) {
                label(cr, rect.x + 14, rect.y + 27, rect.width - 28, 20,
                      completion_fg, map->completions[i].query);
                label(cr, rect.x + 14, rect.y + 49, rect.width - 28, 16, dim, "Complete query");
            } else {
                const OrganicMapsPlace *place = &map->places[i - completions];
                label(cr, rect.x + 14, rect.y + 27, rect.width - 28, 20, result_fg, place->name);
                label(cr, rect.x + 14, rect.y + 49, rect.width - 28, 16, dim, place->address[0] ? place->address : place->category);
            }
        }

        if (!preview_count(map)) {
            const char *line = map->choosing_start ? "From" : "Where to?";
            if (map->query[0])
                line = map->searching || map->search_at ? "Searching..." :
                       map->failed ? "Search unavailable" : "No suggestions";
            center_text(cr, width / 2, 155, 22, dim, line);
        }

        for (size_t i = 0; i < sizeof keys - 1; i++) {
            cairo_rectangle_int_t rect = search_key(i);
            char key[] = { keys[i], 0 };
            button(cr, left + rect.x, rect.y, rect.width, key, bg, fg);
        }

        button(cr, left + 4, SEARCH_FOOTER_Y, SEARCH_SPACE_WIDTH, "Space", bg, fg);
        for (size_t i = 0; i < sizeof extra_keys - 1; i++) {
            cairo_rectangle_int_t rect = extra_key(i);
            char key[] = { extra_keys[i], 0 };
            button(cr, left + rect.x, rect.y, rect.width, key, bg, fg);
        }

        symbol_button(cr, (cairo_rectangle_int_t) {
            left + SEARCH_BACKSPACE_X,
            SEARCH_FOOTER_Y,
            104,
            68
        }, ICON_BACKSPACE, bg, fg);

        symbol_button(cr, (cairo_rectangle_int_t) {
            left + SEARCH_SUBMIT_X,
            SEARCH_FOOTER_Y,
            112,
            68
        }, ICON_SEARCH, accent, card);

        return;
    }

    if (!map->count && !map->suggestions) {
        const char *line = map->searching ? "Searching..." : map->failed ?
                           "Search unavailable" : "No matching places";
        center_text(cr, width / 2, 260, 30, fg, line);
        if (!map->searching) {
            center_text(cr, width / 2, 318, 22, dim, map->no_regions ?
                        "No regional maps installed. Street search needs local map data." :
                        "Check the spelling and that the regional map is installed.");
            center_text(cr, width / 2, 380, 22, accent, "Tap to edit the search");
        }
    }

    int rows = MIN(SEARCH_ROWS, map->count ? map->count - map->search_offset : map->suggestions);
    for (int i = 0; i < rows; i++) {
        cairo_rectangle_int_t rect = search_row(i);
        rect.x += left;
        rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, 22, bg);

        if (!map->count) {
            label(cr, rect.x + 22, rect.y + 35, 756, 25, completion_fg, map->completions[i].query);
            label(cr, rect.x + 22, rect.y + 66, 756, 20, dim, "Continue typing");
            continue;
        }

        const OrganicMapsPlace *place = &map->places[map->search_offset + i];
        int title_width = 756;
        if (map->located) {
            double distance = organicmaps_distance(map->fix.position.latitude, map->fix.position.longitude,
                                                   place->position.latitude, place->position.longitude);
            if (isfinite(distance)) {
                char value[32], display[40];
                navigation_distance(value, sizeof value, distance, map->prefs.units);
                g_snprintf(display, sizeof display, "%s%s", map->stale ? "~" : "", value);
                title_width -= 140;
                center_text(cr, rect.x + rect.width - 79, rect.y + 28, 19, dim, display);
            }
        }

        label(cr, rect.x + 22, rect.y + 35, title_width, 25, result_fg, place->name);

        char detail[sizeof place->address + sizeof place->category + 4];
        const char *category = strcmp(place->name, place->category) ? place->category : "";
        g_snprintf(detail, sizeof detail, "%s%s%s", place->address,
                   place->address[0] && *category ? " · " : "", category);
        int detail_width = 756;
        if (place->opening != OM_OPEN_UNKNOWN) {
            center_text(cr, rect.x + rect.width - 79, rect.y + 62, 19, dim,
                        place->opening == OM_OPEN ? "Open" : "Closed");
            detail_width -= 140;
        }

        label(cr, rect.x + 22, rect.y + 66, detail_width, 20, dim, detail);
    }

    if (map->search_offset)
        button(cr, left, SEARCH_FOOTER_Y, 160, "<", bg, map->search_stale ? dim : fg);
    if (map->search_offset + SEARCH_ROWS < map->count)
        button(cr, left + 640, SEARCH_FOOTER_Y, 160, ">", bg, map->search_stale ? dim : fg);

    if (map->count || map->searching) {
        char range[80];
        if (map->search_stale || !map->count)
            g_strlcpy(range, "Searching...", sizeof range);
        else
            g_snprintf(range, sizeof range, "%d - %d of %d%s%s", map->search_offset + 1,
                       map->search_offset + rows, map->count, map->searching ? "+" : "",
                       map->search_building_only ? " · Unit omitted" : "");
        center_text(cr, width / 2, SEARCH_FOOTER_Y + 34, 21, dim, range);
    }
}

static void
route_duration(char *out, size_t size, int seconds)
{
    int minutes = (int)((MAX(0, seconds) + 59LL) / 60);
    if (minutes >= 60)
        g_snprintf(out, size, "%d h %d min", minutes / 60, minutes % 60);
    else
        g_snprintf(out, size, "%d min", minutes);
}

static char *
route_arrival(const Map *map, int seconds)
{
    gint64 time = g_get_real_time() / G_TIME_SPAN_SECOND + MAX(0, seconds);
    g_autoptr(GDateTime) arrival = g_date_time_new_from_unix_local(time);
    int minutes = g_date_time_get_hour(arrival) * 60 + g_date_time_get_minute(arrival);
    return format_clock(minutes, map->clock_12h);
}

static void
route_chevron(cairo_t *cr, double x, double y, gboolean open, unsigned color)
{
    cairo_save(cr);
    set_color(cr, color);
    cairo_set_line_width(cr, 3);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, x - 8, y + (open ? 4 : -4));
    cairo_line_to(cr, x, y + (open ? -4 : 4));
    cairo_line_to(cr, x + 8, y + (open ? 4 : -4));
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void
draw_panel(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
           unsigned fg, unsigned dim, unsigned accent)
{
    const OrganicMapsGuidance *guide = &map->nav.guide;
    const char *title = map->destination.name;
    const char *subtitle = map->status[0] ? map->status : map->destination.address;
    gboolean selectable = routes_available(map);
    int icon = ICON_ROUTE;
    char heading[128], detail[160], distance[32], duration[32];

    if (map->mode == PIN && !map->located) {
        icon = ICON_POINT;
        if (!map->status[0])
            subtitle = "Search for a start or tap it on the map";
    } else if (map->mode == PREVIEW || map->mode == GUIDANCE) {
        icon = map->mode == GUIDANCE ? ICON_STOP : map->manual || !map->located ? ICON_POINT : ICON_START;
        if (!map->status[0]) {
            double remaining = guide->remaining_m;
            int seconds = guide->seconds;
            if (map->route_count && (map->mode == PREVIEW || seconds <= 0)) {
                remaining = map->routes[0].remaining_m;
                seconds = map->routes[0].seconds;
            }

            if (seconds > 0 || selectable) {
                navigation_distance(distance, sizeof distance, remaining, map->prefs.units);
                route_duration(duration, sizeof duration, seconds);
                if (map->mode == GUIDANCE) {
                    g_autofree char *clock = route_arrival(map, seconds);
                    g_snprintf(heading, sizeof heading, "%s - %s", duration, distance);
                    g_snprintf(detail, sizeof detail, "ETA %s - Route %zu", clock, map->variant + 1);
                    title = heading;
                } else {
                    g_snprintf(detail, sizeof detail, "Route %zu - %s - %s",
                               map->variant + 1, duration, distance);
                }
                subtitle = detail;
            } else {
                subtitle = "Route ready";
            }
        }
    } else if (map->mode == BUILDING) {
        icon = ICON_WAIT;
    }

    PanelLayout layout = panel_layout(map, width);
    cairo_rectangle_int_t rect = layout.body;
    rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, 27, card);
    int tx = rect.x + 18;
    int text_right = layout.overview.width ? layout.overview.x :
                     layout.avoidance.width ? layout.avoidance.x : layout.action.x;
    int text_y = rect.y + (rect.height - PANEL_HEIGHT) / 2;
    int text_width = text_right - PANEL_INSET - tx;

    if (selectable) {
        text_width -= 36;
        route_chevron(cr, text_right - 26, rect.y + rect.height / 2.0,
                      map->routes_open, accent);
    }

    if (map->mode == GUIDANCE && (map->status[0] || title != heading)) {
        label(cr, tx, text_y + 43, text_width, 21, fg, subtitle);
    } else {
        label(cr, tx, text_y + 29, text_width, map->mode == GUIDANCE ? 27 : 23, fg, title);
        label(cr, tx, text_y + 53, text_width, map->mode == GUIDANCE ? 21 : 19, dim, subtitle);
    }

    if (layout.overview.width)
        symbol_button(cr, layout.overview, ICON_OVERVIEW, bg, map->overview ? accent : fg);

    if (layout.avoidance.width) {
        unsigned color = !avoidance_available(map) ? dim : (map->avoid || map->avoid_open) ? accent : fg;
        symbol_button(cr, layout.avoidance, ICON_SETTINGS, bg, color);
    }

    if (map->mode == GUIDANCE) {
        symbol_button(cr, layout.action, icon, 0xba3546, 0xffffff);
    } else {
        gboolean enabled = map->mode != BUILDING;
        symbol_button(cr, layout.action, icon, enabled ? accent : bg, enabled ? card : dim);
        symbol_button(cr, layout.close, ICON_CLOSE, bg, fg);
    }
}

static void
draw_avoidance_menu(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
                    unsigned fg, unsigned dim, unsigned accent)
{
    cairo_rectangle_int_t rect = avoidance_rect(map, width);
    rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, 27, card);
    label(cr, rect.x + 20, rect.y + 32, rect.width - 40, 23, fg,
          map->avoid_error[0] ? map->avoid_error : "Avoid on route");

    for (size_t i = 0; i < G_N_ELEMENTS(exclusions); i++) {
        cairo_rectangle_int_t row = avoidance_row(map, width, i);
        gboolean selected = map->avoid_draft & exclusions[i];
        int cx = row.x + row.width - 29;
        int cy = row.y + row.height / 2;

        rounded_rect(cr, row.x, row.y, row.width, row.height, 18, bg);
        label(cr, row.x + 18, row.y + row.height / 2 + 8, row.width - 70, 24, fg, roads[i]);
        cairo_save(cr);
        cairo_set_line_width(cr, 3);
        set_color(cr, selected ? accent : dim);
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, 12, 0, 2 * G_PI);
        if (selected) {
            cairo_fill(cr);
            set_color(cr, card);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
            cairo_move_to(cr, cx - 5, cy);
            cairo_line_to(cr, cx - 1, cy + 4);
            cairo_line_to(cr, cx + 6, cy - 4);
        }
        cairo_stroke(cr);
        cairo_restore(cr);
    }

    cairo_rectangle_int_t cancel = avoidance_button(map, width, FALSE);
    cairo_rectangle_int_t apply = avoidance_button(map, width, TRUE);
    rounded_rect(cr, cancel.x, cancel.y, cancel.width, cancel.height, 20, bg);
    center_text(cr, cancel.x + cancel.width / 2.0, cancel.y + cancel.height / 2.0, 22, fg, "Cancel");
    rounded_rect(cr, apply.x, apply.y, apply.width, apply.height, 20, accent);
    center_text(cr, apply.x + apply.width / 2.0, apply.y + apply.height / 2.0, 22, card, "Apply");
}

static void
draw_route_menu(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
                unsigned fg, unsigned dim, unsigned accent)
{
    cairo_rectangle_int_t rect = routes_rect(map, width);
    rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, 27, card);
    label(cr, rect.x + 20, rect.y + 32, rect.width - 40, 23, fg,
          map->route_error ? "Route no longer available" : "Choose route");

    for (size_t i = 0; i < map->route_count; i++) {
        const OrganicMapsAlternative *route = &map->routes[i];
        cairo_rectangle_int_t row = route_row(map, width, i);
        unsigned primary = route->active ? accent : fg;
        char title[32], time[32], distance[32], eta[64];
        g_snprintf(title, sizeof title, "Route %zu", route->index + 1);
        if (route->seconds >= 0 && route->remaining_m >= 0) {
            route_duration(time, sizeof time, route->seconds);
            navigation_distance(distance, sizeof distance, route->remaining_m, map->prefs.units);
            g_autofree char *clock = route_arrival(map, route->seconds);
            g_snprintf(eta, sizeof eta, "ETA %s", clock);
        } else {
            g_strlcpy(eta, "ETA on selection", sizeof eta);
            g_strlcpy(time, "Recalculate", sizeof time);
            distance[0] = 0;
        }

        rounded_rect(cr, row.x, row.y, row.width, row.height, 18, bg);
        cairo_save(cr);
        set_color(cr, primary);
        cairo_set_line_width(cr, 3);
        cairo_arc(cr, row.x + 26, row.y + row.height / 2.0, 10, 0, 2 * G_PI);
        cairo_stroke(cr);
        if (route->active) {
            cairo_arc(cr, row.x + 26, row.y + row.height / 2.0, 5, 0, 2 * G_PI);
            cairo_fill(cr);
        }
        cairo_restore(cr);

        int left = row.x + 48;
        int left_width = row.width / 2 - 48;
        label(cr, left, row.y + 27, left_width, 23, primary, title);
        label(cr, left, row.y + 51, left_width, 18, dim, eta);
        center_text(cr, row.x + row.width * 0.75, row.y + 21, 24, primary, time);
        center_text(cr, row.x + row.width * 0.75, row.y + 48, 20, dim, distance);
    }
}

static void
draw_routes(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
            unsigned fg, unsigned dim, unsigned accent)
{
    if (map->routes_progress <= 0 || !routes_available(map))
        return;

    if (map->routes_progress >= 1) {
        draw_route_menu(cr, map, width, card, bg, fg, dim, accent);
        return;
    }

    double ease = 1 - pow(1 - map->routes_progress, 3);
    cairo_rectangle_int_t rect = routes_rect(map, width);
    cairo_save(cr);
    cairo_rectangle(cr, rect.x, rect.y, rect.width, rect.height);
    cairo_clip(cr);
    cairo_push_group(cr);
    cairo_translate(cr, 0, ROUTE_MENU_SLIDE * (1 - ease));
    draw_route_menu(cr, map, width, card, bg, fg, dim, accent);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, ease);
    cairo_restore(cr);
}

static void
draw_credit(cairo_t *cr, const Map *map, int width, unsigned card, unsigned dim)
{
    cairo_rectangle_int_t rect = credit_rect(map, width);
    rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, 12, card);
    center_text(cr, rect.x + CREDIT_SPLIT / 2.0, rect.y + rect.height / 2.0,
                14, dim, "Map data © OpenStreetMap");
    center_text(cr, rect.x + CREDIT_SPLIT + (rect.width - CREDIT_SPLIT) / 2.0,
                rect.y + rect.height / 2.0, 14, dim, "and Organic Maps");
}

static void
draw_coverage(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
              unsigned dim, unsigned accent)
{
    if (!map->coverage[0] || !coverage_available(map))
        return;

    cairo_rectangle_int_t rect = coverage_rect(map, width);
    rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, 24, card);

    int text_width = rect.width - 84;
    if (map->coverage_activity[0]) {
        int badge = rect.x + rect.width - 68 - COVERAGE_BADGE_WIDTH;
        rounded_rect(cr, badge, rect.y + 12, COVERAGE_BADGE_WIDTH, 36, 18, bg);
        center_text(cr, badge + COVERAGE_BADGE_WIDTH / 2.0, rect.y + rect.height / 2.0,
                    17, accent, map->coverage_activity);
        text_width -= COVERAGE_BADGE_WIDTH + 12;
    }

    label(cr, rect.x + 20, rect.y + 39, text_width, 21, dim, map->coverage);
    map_symbol(cr, rect.x + rect.width - 34, rect.y + rect.height / 2,
               ICON_ZOOM_OUT, card, accent);
}

static void
draw_controls(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
              unsigned fg, unsigned dim, unsigned accent)
{
    cairo_rectangle_int_t speed = speed_rect(width);

    if (map->mode < PIN) {
        for (int i = 0; i < 3; i++)
            symbol_button(cr, (cairo_rectangle_int_t) {
                20 + 88 * i,
                20,
                CONTROL_WIDTH,
                CONTROL_HEIGHT
            }, i, card, fg);
    } else {
        if (map->mode == PIN) {
            symbol_button(cr, pin_button_rect(0), ICON_BOOKMARK, card, fg);
            symbol_button(cr, pin_button_rect(1), ICON_FAVOURITE, card, fg);
        }

        draw_panel(cr, map, width, card, bg, fg, dim, accent);

        if (map->mode == PREVIEW) {
            button(cr, 20, 20, 230, "Turns", card, fg);
        } else if (map->mode == GUIDANCE) {
            Navigation nav = map->nav;
            nav.open = FALSE;
            navigation_draw(cr, &nav, map->prefs.units, width, card, bg, fg, accent);
            double limit = nav.guide.speed_limit_mps;
            if (map->located && !map->stale && !nav.rebuilding && limit > 0) {
                char value[24];
                cairo_rectangle_int_t rect = limit_rect(width);
                g_snprintf(value, sizeof value, "%.0f", speed_value(map, limit));
                rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, rect.width / 2, 0xc62828);
                rounded_rect(cr, rect.x + 6, rect.y + 6, rect.width - 12, rect.height - 12,
                             (rect.width - 12) / 2, 0xffffff);
                center_text(cr, rect.x + rect.width / 2, rect.y + rect.height / 2, 24, 0x131313, value);
            }
        }
    }

    if (speed_visible(map)) {
        char value[32];
        g_snprintf(value, sizeof value, "%.0f", speed_value(map, map->fix.speed));
        rounded_rect(cr, speed.x, speed.y, speed.width, speed.height, 24, card);
        center_text(cr, speed.x + speed.width / 2, speed.y + speed.height / 2, 30, fg, value);
    }

    if (map->mode == GUIDANCE && map->camera.visible && map->located && !map->stale) {
        char warning[64] = "Speed camera ahead";
        if (map->camera.limit_kmh > 0)
            g_snprintf(warning, sizeof warning, "Speed camera - %.0f",
                       speed_value(map, map->camera.limit_kmh / 3.6));
        button(cr, 20, navigation_warning_y(&map->nav), 370, warning,
               map->camera.exceeded ? 0xba3546 : 0xffc14a,
               map->camera.exceeded ? 0xffffff : 0x161616);
    }

    if (map->mode == GUIDANCE) {
        cairo_rectangle_int_t rect = perspective_rect();
        rounded_rect(cr, rect.x, rect.y, rect.width, rect.height, rect.width / 2.0, card);
        center_text(cr, rect.x + rect.width / 2, rect.y + rect.height / 2, 24,
                    map->perspective ? accent : fg, map->perspective ? "3D" : "2D");
    }

    for (int i = 0; i < 3; i++) {
        int icon = i == 0 ? ICON_PLUS : i == 1 ? ICON_MINUS :
                   map->located ? ICON_LOCATION : ICON_NO_LOCATION;
        unsigned color = i < 2 ? fg : !map->located || map->stale ? dim : map->centered ? accent : fg;
        symbol_button(cr, control_rect(i), icon, card, color);
    }

    draw_coverage(cr, map, width, card, bg, dim, accent);
    draw_credit(cr, map, width, card, dim);
    draw_routes(cr, map, width, card, bg, fg, dim, accent);
}

static void
draw_overlay(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
             unsigned fg, unsigned dim, unsigned accent)
{
    if (map->avoid_open) {
        draw_avoidance_menu(cr, map, width, card, bg, fg, dim, accent);
    } else if (map->nav.open) {
        navigation_draw(cr, &map->nav, map->prefs.units, width, card, bg, fg, accent);
        if (map->manual) {
            g_autoptr(GDateTime) arrival = g_date_time_new_from_unix_local(map->arrival_minute * 60);
            int minutes = g_date_time_get_hour(arrival) * 60 + g_date_time_get_minute(arrival);
            g_autofree char *clock = format_clock(minutes, map->clock_12h);
            char eta[96];
            g_snprintf(eta, sizeof eta, "%d min - Arrive %s", (map->nav.guide.seconds + 59) / 60, clock);
            center_text(cr, width / 2 + 125, 64, 23, accent, eta);
        }
    } else if (map->sheet) {
        draw_sheet(cr, map, width, card, bg, fg, dim, accent);
    } else if (map->mode >= KEYBOARD && map->mode <= PLACES) {
        draw_search(cr, map, width, card, bg, fg, dim, accent);
    }
}

static void
blend_overlay(cairo_t *cr, const Map *map, int width, unsigned card, unsigned bg,
              unsigned fg, unsigned dim, unsigned accent, double opacity, double dy)
{
    if (!map || opacity <= 0)
        return;

    cairo_save(cr);
    cairo_push_group(cr);
    cairo_translate(cr, 0, dy);
    draw_overlay(cr, map, width, card, bg, fg, dim, accent);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, opacity);
    cairo_restore(cr);
}

void
draw_map(cairo_t *cr, const Map *map, gboolean light, unsigned accent,
         int x, int y, int width, int height)
{
    unsigned card = light ? LIGHT_CARD : COLOR_CARD;
    unsigned bg = light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned fg = light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = light ? LIGHT_DIM : COLOR_DIM;
    double left, top, right, bottom;

    cairo_clip_extents(cr, &left, &top, &right, &bottom);
    if (left >= x + width || right <= x || top >= y + height || bottom <= y)
        return;

    cairo_save(cr);
    cairo_translate(cr, x, y);
    rounded_path(cr, 0, 0, width, height, 32);
    cairo_clip(cr);
    if (!map->serial) {
        set_color(cr, card);
        cairo_paint(cr);
        center_text(cr, width / 2, height / 2, 26, dim,
                    map->failure[0] ? map->failure : "Loading map...");
        cairo_restore(cr);
        return;
    }

    cairo_set_source_surface(cr, map->frame, (width - SHELL_WIDTH) / 2, 0);
    cairo_paint(cr);
    draw_controls(cr, map, width, card, bg, fg, dim, accent);

    int current = overlay_kind(map);
    if (map->overlay_at) {
        double t = map->overlay_progress;
        double ease = 1 - pow(1 - t, 3);
        double shade = map->overlay_previous ? (current ? 1 : 1 - ease) : ease;
        cairo_set_source_rgba(cr, 0, 0, 0, 0.18 * shade);
        cairo_paint(cr);
        blend_overlay(cr, map->overlay_previous, width, card, bg, fg, dim, accent,
                      1 - ease, 18 * ease);
        if (current)
            blend_overlay(cr, map, width, card, bg, fg, dim, accent,
                          ease, 18 * (1 - ease));
    } else if (current) {
        cairo_set_source_rgba(cr, 0, 0, 0, 0.18);
        cairo_paint(cr);
        draw_overlay(cr, map, width, card, bg, fg, dim, accent);
    }

    cairo_restore(cr);
}
