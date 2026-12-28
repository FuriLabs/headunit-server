/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef SHELL_PRIVATE_H
#define SHELL_PRIVATE_H

#include "applet/shell.h"
#include "applet/battery.h"
#include "applet/calendar.h"
#include "daemon/location.h"
#include "applet/motion.h"
#include "applet/map.h"
#include "applet/music.h"
#include "applet/telephony.h"
#include "applet/notifications.h"
#include "applet/weather.h"

#include <glib.h>

#define COLOR_BG 0x0c1116
#define COLOR_CARD 0x1b242e
#define COLOR_BUTTON 0x293540
#define COLOR_TEXT 0xf2f5f8
#define COLOR_DIM 0xb5c6d5
#define COLOR_ACCENT 0x94defb

#define LIGHT_BG 0xe8eef3
#define LIGHT_CARD 0xffffff
#define LIGHT_BUTTON 0xdce6ef
#define LIGHT_TEXT 0x172536
#define LIGHT_DIM 0x4e6377
#define LIGHT_ACCENT 0x12649b

typedef struct preferences Preferences;

typedef enum {
    PAGE_HOME,
    PAGE_MEDIA,
    PAGE_NAVIGATION,
    PAGE_SETTINGS,
    PAGE_TELEPHONY,
    PAGE_CONFIRM,
    PAGE_LINE,
    PAGE_RING,
    PAGE_DRAWER,
    PAGE_BATTERY,
    PAGE_MOTION,
    PAGE_WEATHER,
    PAGE_CALENDAR,
    PAGE_DRIVING,
    PAGE_ABOUT
} shell_page;

typedef enum {
    ACTION_LAUNCHER,
    ACTION_BATTERY,
    ACTION_MOTION,
    ACTION_MEDIA,
    ACTION_NAVIGATION,
    ACTION_SETTINGS,
    ACTION_PREVIOUS,
    ACTION_PLAY,
    ACTION_NEXT,
    ACTION_SECTION,
    ACTION_THEME,
    ACTION_ACCENT,
    ACTION_DRIVING,
    ACTION_WALLPAPER,
    ACTION_PRIVACY,
    ACTION_CALENDAR,
    ACTION_MONTH_PREV,
    ACTION_MONTH_NEXT,
    ACTION_DAY_PREV,
    ACTION_DAY_NEXT,
    ACTION_TODAY,
    ACTION_EVENTS_PREV,
    ACTION_EVENTS_NEXT,
    ACTION_WEATHER,
    ACTION_NOTIFICATIONS,
    ACTION_TELEPHONY,
    ACTION_CONTACTS,
    ACTION_RECENTS,
    ACTION_CANCEL,
    ACTION_DIAL,
    ACTION_ANSWER,
    ACTION_HANGUP
} shell_action;

typedef struct {
    int x;
    int y;
    int w;
    int h;
    const char *label;
    shell_action action;
} shell_button;

typedef struct {
    shell_page page;
    shell_page previous_page;
    Preferences *preferences;
    int theme;
    gboolean clock_12h;
    gboolean system_accent;
    unsigned accent;
    gboolean right_hand;
    gboolean system_wallpaper;
    cairo_surface_t *wallpaper;
    guint wallpaper_revision;
    int width;
    int height;
    shell_action recent[3];
    gboolean light;
    Telephony *telephony;
    CallInfo call;
    CallRequest request;
    ContactPage contacts;
    gboolean recents;
    int scroll;
    int drag_y;
    int drag_scroll;
    gboolean tracking;
    gboolean dragging;
    Contact selected;
    Battery *battery;
    Map *map;
    guint64 map_revision;
    gboolean map_touching;
    Location *location;
    LocationInfo readings;
    Calendar *calendar;
    const CalendarMonth *month;
    GDate date;
    int event_offset;
    int event_count;
    Weather *weather;
    Music *music;
    MusicInfo info;
    Notifications *notifications;
    NotificationInfo note;
    gboolean list_hidden;
    gboolean list_open;
    int banner_y;
    guint64 dismiss_serial;
    int dismiss_target;
    gboolean hidden;
    int focus;
    int pressed;
    char status[48];
} shell_state;

typedef struct {
    cairo_surface_t *frame;
    cairo_surface_t *outgoing;
    shell_page page;
    shell_page from;
    gboolean list_hidden;
    double expand_from;
    double expansion;
    gint64 expand_start;
    char track[512];
    gboolean light;
    gboolean hidden;
    gint64 page_start;
    gint64 dock_start;
    shell_action recent[3];
    shell_action previous[3];
    gint64 banner_start;
    NotificationItem banner;
    NotificationItem leaving;
    gint64 list_start;
    gboolean list_open;
    double list_from;
    gint64 rows_start;
    NotificationInfo rows;
    NotificationInfo old_rows;
    guint day;
    int event_offset;
    gint64 press_start;
    int pressed;
} Motion;

typedef struct {
    cairo_surface_t *target;
    cairo_region_t *page;
    cairo_region_t *output;
    shell_state previous;
    WeatherInfo weather;
    BatteryInfo battery;
    guintptr month;
    int minute;
    int today;
    gint64 last;
} Damage;

struct shell {
    Damage damage;
    Motion motion;
    GMutex lock;
    shell_state state;
};

#define GRID_X 36
#define GRID_Y 181
#define CELL_W 92
#define CELL_H 70
#define DAY_HIT 100
#define AGENDA_ROWS 3

#define LIST_TOP 124
#define ROW_HEIGHT 94
#define LIST_HEIGHT (5 * ROW_HEIGHT)
#define FIRST_ROW 7
#define PHONE_ROW (FIRST_ROW + 2)

#define DASHBOARD_HEIGHT 634
#define SIDEBAR_WIDTH 420
#define SIDEBAR_OFFSET(right) ((right) ? SIDEBAR_WIDTH / 2 - 1064 : SHELL_WIDTH - SIDEBAR_WIDTH / 2 - 1064)

/**
 * Look up a dock or page button.
 *
 * @param state Shell snapshot
 * @param index Button index
 * @return Button definition or NULL
 */
const shell_button *
get_button(const shell_state *state, int index);

/**
 * Count the dock and page buttons.
 *
 * @param state Shell snapshot
 * @return Number of buttons
 */
int
button_count(const shell_state *state);

/**
 * Check whether the current call permits a button action.
 *
 * @param state Shell snapshot
 * @param button Button definition
 * @return TRUE when the action is available
 */
gboolean
call_enabled(const shell_state *state, const shell_button *button);

/**
 * Find the maximum contact list offset.
 *
 * @param state Shell snapshot
 * @return Maximum offset in pixels
 */
int
scroll_limit(const shell_state *state);

/**
 * Find the first weekday of the displayed month.
 *
 * @param date Selected date
 * @return Column index starting at Monday
 */
int
first_weekday(const GDate *date);

/**
 * Resolve a button including recent app shortcuts.
 *
 * @param state Shell snapshot
 * @param index Button index
 * @param button Button definition
 * @return Action assigned to the button
 */
shell_action
button_action(const shell_state *state, int index, const shell_button *button);

/**
 * Check whether the current page allows the active banner.
 *
 * @param state Shell snapshot
 * @return TRUE when the banner should appear
 */
gboolean
banner_visible(const shell_state *state);

/**
 * Draw the notification card and its animated rows.
 *
 * @param cr Cairo context
 * @param state Shell snapshot
 * @param motion Animation state
 * @param rows Notification row transition progress
 */
void
draw_notification_list(cairo_t *cr, const shell_state *state, const Motion *motion, double rows);

/**
 * Compute page and output damage in framebuffer pixels.
 *
 * @param shell Shell owning the retained surfaces
 * @param state Current shell snapshot
 * @param surface Destination framebuffer
 * @param now Monotonic frame time in microseconds
 */
void
damage_update(Shell *shell, const shell_state *state, cairo_surface_t *surface, gint64 now);

/**
 * Draw the active page below the controls.
 *
 * @param cr Cairo context
 * @param state Shell snapshot
 * @param motion Animation state
 * @param rows Notification row transition progress
 * @param shift Map expansion in pixels
 */
void
render_page(cairo_t *cr, const shell_state *state, const Motion *motion, double rows, double shift);

#endif
