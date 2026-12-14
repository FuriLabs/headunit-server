/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "shell.h"
#include "battery.h"
#include "calendar.h"
#include "music.h"
#include "telephony.h"
#include "notifications.h"
#include "weather.h"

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
    PAGE_WEATHER,
    PAGE_CALENDAR
} shell_page;

typedef enum {
    ACTION_LAUNCHER,
    ACTION_BATTERY,
    ACTION_MEDIA,
    ACTION_NAVIGATION,
    ACTION_SETTINGS,
    ACTION_PREVIOUS,
    ACTION_PLAY,
    ACTION_NEXT,
    ACTION_THEME,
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
    shell_action recent[3];
    gboolean light;
    Telephony *telephony;
    CallInfo call;
    CallRequest request;
    ContactPage contacts;
    int scroll;
    int drag_y;
    int drag_scroll;
    gboolean tracking;
    gboolean dragging;
    Contact selected;
    Battery *battery;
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

struct shell {
    Motion motion;
    GMutex lock;
    shell_state state;
};

static const shell_button dock[] = {
    { 24, 644, 68, 60, NULL, ACTION_LAUNCHER },
    { 498, 644, 84, 60, NULL, ACTION_NAVIGATION },
    { 598, 644, 84, 60, NULL, ACTION_MEDIA },
    { 698, 644, 84, 60, NULL, ACTION_TELEPHONY },
    { 919, 644, 122, 60, NULL, ACTION_WEATHER },
    { 1053, 644, 60, 60, NULL, ACTION_NOTIFICATIONS },
    { 1125, 644, 143, 60, NULL, ACTION_CALENDAR }
};

static const shell_button apps[] = {
    { 108, 94, 200, 200, NULL, ACTION_NAVIGATION },
    { 396, 94, 200, 200, NULL, ACTION_MEDIA },
    { 684, 94, 200, 200, NULL, ACTION_TELEPHONY },
    { 972, 94, 200, 200, NULL, ACTION_WEATHER },
    { 108, 346, 200, 200, NULL, ACTION_CALENDAR },
    { 396, 346, 200, 200, NULL, ACTION_NOTIFICATIONS },
    { 684, 346, 200, 200, NULL, ACTION_BATTERY },
    { 972, 346, 200, 200, NULL, ACTION_SETTINGS }
};

#define GRID_X 36
#define GRID_Y 181
#define CELL_W 92
#define CELL_H 70
#define DAY_HIT 100
#define AGENDA_ROWS 3

static const shell_button calendar_buttons[] = {
    { 380, 46, 110, 68, "Today", ACTION_TODAY },
    { 504, 46, 78, 68, NULL, ACTION_MONTH_PREV },
    { 596, 46, 78, 68, NULL, ACTION_MONTH_NEXT },
    { 1070, 46, 78, 68, NULL, ACTION_DAY_PREV },
    { 1162, 46, 78, 68, NULL, ACTION_DAY_NEXT },
    { 740, 528, 138, 64, "Earlier", ACTION_EVENTS_PREV },
    { 1102, 528, 138, 64, "Later", ACTION_EVENTS_NEXT }
};

#define LIST_TOP 124
#define ROW_HEIGHT 94
#define LIST_HEIGHT (5 * ROW_HEIGHT)
#define FIRST_ROW ((int)G_N_ELEMENTS(dock))

G_STATIC_ASSERT(CONTACT_PAGE_SIZE >= LIST_HEIGHT / ROW_HEIGHT + 1);

static const shell_button confirm_buttons[] = {
    { 324, 406, 288, 88, "Cancel", ACTION_CANCEL },
    { 668, 406, 288, 88, "Call", ACTION_DIAL }
};

static const shell_button ring_buttons[] = {
    { 324, 406, 288, 88, "Answer", ACTION_ANSWER },
    { 668, 406, 288, 88, "Decline", ACTION_HANGUP }
};

static const shell_button line_buttons[] = {
    { 480, 406, 320, 88, "End call", ACTION_HANGUP }
};

static const shell_button home_buttons[] = {
    { 884, 270, 104, 70, NULL, ACTION_PREVIOUS },
    { 1004, 270, 112, 70, NULL, ACTION_PLAY },
    { 1132, 270, 104, 70, NULL, ACTION_NEXT }
};

static const shell_button media_buttons[] = {
    { 540, 390, 180, 84, NULL, ACTION_PREVIOUS },
    { 740, 390, 180, 84, NULL, ACTION_PLAY },
    { 940, 390, 180, 84, NULL, ACTION_NEXT }
};

static const shell_button settings_buttons[] = {
    { 64, 210, 330, 86, "Light theme", ACTION_THEME },
    { 416, 210, 330, 86, "Hide message text", ACTION_PRIVACY }
};

static int
page_buttons(shell_page page, const shell_button **buttons)
{
    switch (page) {
    case PAGE_DRAWER:
        *buttons = apps;
        return G_N_ELEMENTS(apps);
    case PAGE_CALENDAR:
        *buttons = calendar_buttons;
        return G_N_ELEMENTS(calendar_buttons);
    case PAGE_CONFIRM:
        *buttons = confirm_buttons;
        return G_N_ELEMENTS(confirm_buttons);
    case PAGE_RING:
        *buttons = ring_buttons;
        return G_N_ELEMENTS(ring_buttons);
    case PAGE_LINE:
        *buttons = line_buttons;
        return G_N_ELEMENTS(line_buttons);
    case PAGE_HOME:
        *buttons = home_buttons;
        return G_N_ELEMENTS(home_buttons);
    case PAGE_MEDIA:
        *buttons = media_buttons;
        return G_N_ELEMENTS(media_buttons);
    case PAGE_SETTINGS:
        *buttons = settings_buttons;
        return G_N_ELEMENTS(settings_buttons);
    default:
        *buttons = NULL;
        return 0;
    }
}

static const shell_button *
get_button(shell_page page, int index)
{
    const shell_button *buttons;
    int count = page_buttons(page, &buttons);

    if (index < 0)
        return NULL;
    if (index < (int)G_N_ELEMENTS(dock))
        return &dock[index];

    index -= G_N_ELEMENTS(dock);
    return index < count ? &buttons[index] : NULL;
}

static int
button_count(shell_page page)
{
    const shell_button *buttons;
    return G_N_ELEMENTS(dock) + page_buttons(page, &buttons);
}

static int
hit_button(shell_page page, int x, int y)
{
    for (int i = 0; i < button_count(page); i++) {
        const shell_button *button = get_button(page, i);
        if (x >= button->x && x < button->x + button->w &&
            y >= button->y && y < button->y + button->h)
            return i;
    }

    return -1;
}

static shell_page
call_page(const CallInfo *info)
{
    if (!strcmp(info->state, "incoming") || !strcmp(info->state, "waiting"))
        return PAGE_RING;
    return *info->path ? PAGE_LINE : PAGE_TELEPHONY;
}

static gboolean
call_enabled(const shell_state *state, const shell_button *button)
{
    const CallInfo *call = &state->call;
    if (button->action < ACTION_CANCEL)
        return TRUE;
    if (call->busy || state->request != CALL_NONE)
        return FALSE;
    switch (button->action) {
    case ACTION_DIAL:
        return call->can_dial && *state->selected.number;
    default:
        return TRUE;
    }
}

static int
scroll_limit(const shell_state *state)
{
    return MAX(0, (int)state->contacts.total * ROW_HEIGHT - LIST_HEIGHT);
}

static gboolean
in_list(int x, int y)
{
    return x >= 48 && x < 1224 && y >= LIST_TOP && y < LIST_TOP + LIST_HEIGHT;
}

static int
contact_at(const shell_state *state, int x, int y)
{
    if (!in_list(x, y))
        return -1;

    int row = (state->scroll + y - LIST_TOP) / ROW_HEIGHT;
    return row < (int)state->contacts.total ? FIRST_ROW + row : -1;
}

static int
first_weekday(const GDate *date)
{
    GDate first = *date;
    g_date_set_day(&first, 1);
    return g_date_get_weekday(&first) - 1;
}

static int
calendar_hit(const GDate *date, int x, int y)
{
    if (x < GRID_X || x >= GRID_X + 7 * CELL_W || y < GRID_Y || y >= GRID_Y + 6 * CELL_H)
        return -1;

    int day = (y - GRID_Y) / CELL_H * 7 + (x - GRID_X) / CELL_W - first_weekday(date) + 1;
    int days = g_date_get_days_in_month(g_date_get_month(date), g_date_get_year(date));
    return day >= 1 && day <= days ? DAY_HIT + day : -1;
}

static void
move_date(shell_state *state, shell_action action)
{
    GDate date = state->date;
    if (g_date_valid(&date) && g_date_get_year(&date) == 1 &&
        g_date_get_month(&date) == G_DATE_JANUARY &&
        (action == ACTION_MONTH_PREV || (action == ACTION_DAY_PREV && g_date_get_day(&date) == 1)))
        return;

    switch (action) {
    case ACTION_MONTH_PREV:
        g_date_subtract_months(&date, 1);
        break;
    case ACTION_MONTH_NEXT:
        g_date_add_months(&date, 1);
        break;
    case ACTION_DAY_PREV:
        g_date_subtract_days(&date, 1);
        break;
    case ACTION_DAY_NEXT:
        g_date_add_days(&date, 1);
        break;
    default:
        g_date_set_time_t(&date, time(NULL));
        break;
    }

    if (g_date_get_year(&date) >= 1 && g_date_get_year(&date) <= 9998)
        state->date = date;
    state->event_offset = 0;
}

static shell_action
button_action(const shell_state *state, int index, const shell_button *button)
{
    if (index > 0 && index <= (int)G_N_ELEMENTS(state->recent))
        return state->recent[index - 1];

    return button->action;
}

static void
remember_app(shell_state *state, shell_action action)
{
    guint i = 0;
    while (i + 1 < G_N_ELEMENTS(state->recent) && state->recent[i] != action)
        i++;

    while (i > 0) {
        state->recent[i] = state->recent[i - 1];
        i--;
    }

    state->recent[0] = action;
    state->focus = 1;
}

static void
activate(shell_state *state, int index)
{
    if (state->page == PAGE_CALENDAR && index > DAY_HIT) {
        g_date_set_day(&state->date, index - DAY_HIT);
        state->event_offset = 0;
        return;
    }

    if (state->page == PAGE_TELEPHONY && index >= FIRST_ROW) {
        int row = index - FIRST_ROW - (int)state->contacts.offset;
        if (row < 0 || row >= CONTACT_PAGE_SIZE || !*state->contacts.rows[row].number ||
            state->call.busy || state->request != CALL_NONE)
            return;

        state->selected = state->contacts.rows[row];
        state->page = PAGE_CONFIRM;
        state->focus = FIRST_ROW;
        return;
    }

    const shell_button *button = get_button(state->page, index);
    if (!button || !call_enabled(state, button))
        return;

    shell_action action = button_action(state, index, button);
    if (action != ACTION_NOTIFICATIONS)
        state->list_open = FALSE;

    if (action != ACTION_LAUNCHER && (index < FIRST_ROW || state->page == PAGE_DRAWER)) {
        if (state->page == PAGE_DRAWER)
            state->page = state->previous_page;

        if (action != ACTION_NOTIFICATIONS || index >= FIRST_ROW ||
            index <= (int)G_N_ELEMENTS(state->recent))
            remember_app(state, action);
    }

    switch (action) {
    case ACTION_NOTIFICATIONS:
        if (index >= FIRST_ROW) {
            if (state->page == PAGE_HOME)
                state->list_hidden = FALSE;
            else
                state->list_open = TRUE;
            break;
        }
        if (state->page == PAGE_HOME)
            state->list_hidden = !state->list_hidden;
        else
            state->list_open = !state->list_open;
        break;
    case ACTION_CALENDAR:
        state->page = PAGE_CALENDAR;
        move_date(state, ACTION_TODAY);
        break;
    case ACTION_TODAY:
    case ACTION_MONTH_PREV:
    case ACTION_MONTH_NEXT:
    case ACTION_DAY_PREV:
    case ACTION_DAY_NEXT:
        move_date(state, button->action);
        break;
    case ACTION_EVENTS_PREV:
        state->event_offset = MAX(0, state->event_offset - AGENDA_ROWS);
        break;
    case ACTION_EVENTS_NEXT:
        if (state->event_offset + AGENDA_ROWS < state->event_count)
            state->event_offset += AGENDA_ROWS;
        break;
    case ACTION_WEATHER:
        state->page = PAGE_WEATHER;
        break;
    case ACTION_TELEPHONY:
        state->page = call_page(&state->call);
        break;
    case ACTION_CANCEL:
        state->page = PAGE_TELEPHONY;
        state->focus = 0;
        break;
    case ACTION_DIAL:
        state->request = CALL_DIAL;
        break;
    case ACTION_ANSWER:
        state->request = CALL_ANSWER;
        break;
    case ACTION_HANGUP:
        state->request = CALL_HANGUP;
        break;
    case ACTION_LAUNCHER:
        if (state->page == PAGE_DRAWER) {
            state->page = state->previous_page;
            state->focus = 0;
        } else {
            state->previous_page = state->page >= PAGE_TELEPHONY && state->page <= PAGE_RING ?
                                   call_page(&state->call) : state->page;
            state->page = PAGE_DRAWER;
            state->focus = FIRST_ROW;
        }
        break;
    case ACTION_BATTERY:
        state->page = PAGE_BATTERY;
        break;
    case ACTION_MEDIA:
        state->page = PAGE_MEDIA;
        break;
    case ACTION_NAVIGATION:
        state->page = state->page == PAGE_HOME ? PAGE_NAVIGATION : PAGE_HOME;
        break;
    case ACTION_SETTINGS:
        state->page = PAGE_SETTINGS;
        break;
    case ACTION_PREVIOUS:
        music_command(state->music, "Previous");
        break;
    case ACTION_PLAY:
        music_command(state->music, "PlayPause");
        break;
    case ACTION_NEXT:
        music_command(state->music, "Next");
        break;
    case ACTION_PRIVACY:
        state->hidden = !state->hidden;
        break;
    case ACTION_THEME:
        state->light = !state->light;
        break;
    }
}

Shell *
shell_new(void)
{
    Shell *shell = g_new0(Shell, 1);
    g_mutex_init(&shell->lock);
    for (guint i = 0; i < G_N_ELEMENTS(shell->state.recent); i++)
        shell->state.recent[i] = dock[i + 1].action;

    shell->state.telephony = telephony_new();
    shell->state.battery = battery_new();
    shell->state.calendar = calendar_new();
    shell->state.weather = weather_new();
    shell->state.music = music_new();
    shell->state.notifications = notifications_new();
    shell->state.pressed = -1;
    shell_set_status(shell, "LOCAL PREVIEW");
    return shell;
}

void
shell_free(Shell *shell)
{
    if (!shell)
        return;

    g_clear_pointer(&shell->motion.frame, cairo_surface_destroy);
    g_clear_pointer(&shell->motion.outgoing, cairo_surface_destroy);
    notifications_free(shell->state.notifications);
    telephony_free(shell->state.telephony);
    battery_free(shell->state.battery);
    calendar_free(shell->state.calendar);
    weather_free(shell->state.weather);
    music_free(shell->state.music);
    g_mutex_clear(&shell->lock);
    g_free(shell);
}

void
shell_set_status(Shell *shell, const char *status)
{
    g_mutex_lock(&shell->lock);
    g_strlcpy(shell->state.status, status, sizeof shell->state.status);
    g_mutex_unlock(&shell->lock);
}

static gboolean
banner_visible(const shell_state *state)
{
    return state->note.banner && (state->page < PAGE_TELEPHONY || state->page > PAGE_RING);
}

static int
notification_hit(int x, int y)
{
    if (x >= 1160 && x < 1264 && y >= 392 && y < 440)
        return 1;

    if (x >= 1196 && x < 1264 && y >= 440 && y < 440 + 58 * NOTIFICATION_LIMIT)
        return 2 + (y - 440) / 58;

    return 0;
}

void
shell_touch(Shell *shell, headunit_touch_action action, int x, int y)
{
    g_mutex_lock(&shell->lock);
    shell_state *state = &shell->state;
    gboolean visible = state->list_open || (state->page == PAGE_HOME && !state->list_hidden);
    int target = visible ? notification_hit(x, y) : 0;
    if (banner_visible(state) && x >= 48 && x < 728 && y >= state->banner_y && y < state->banner_y + 142)
        target = -1;

    if (action == HEADUNIT_TOUCH_DOWN) {
        state->dismiss_target = 0;
        if (target && state->note.count && target <= (int)state->note.count + 1) {
            state->dismiss_target = target;
            state->dismiss_serial = target < 0 ? state->note.current.serial :
                                    state->note.items[target == 1 ? 0 : target - 2].serial;
            state->tracking = FALSE;
            state->pressed = -1;
        }
    }

    if (state->dismiss_target) {
        if (action == HEADUNIT_TOUCH_UP) {
            if (target == state->dismiss_target)
                notifications_dismiss(state->notifications, state->dismiss_serial, target == 1);

            state->dismiss_target = 0;
        }

        g_mutex_unlock(&shell->lock);
        return;
    }

    if (state->list_open && y < 638) {
        if (action == HEADUNIT_TOUCH_DOWN) {
            state->list_open = FALSE;
            state->tracking = FALSE;
            state->pressed = -1;
        }

        g_mutex_unlock(&shell->lock);
        return;
    }

    int button_y = y;
    if (state->page == PAGE_HOME && state->list_hidden && y < 638)
        button_y -= 248;

    int hit = hit_button(state->page, x, button_y);
    if (state->page == PAGE_CALENDAR && hit < 0)
        hit = calendar_hit(&state->date, x, y);

    if (action == HEADUNIT_TOUCH_DOWN) {
        state->tracking = state->page == PAGE_TELEPHONY && in_list(x, y);
        state->dragging = FALSE;
        if (state->tracking) {
            state->drag_y = y;
            state->drag_scroll = state->scroll;
            hit = contact_at(state, x, y);
        }

        state->pressed = hit;
        if (hit >= 0 && (state->page != PAGE_CALENDAR || hit < DAY_HIT))
            state->focus = hit;
    } else if (state->tracking && state->page == PAGE_TELEPHONY) {
        int delta = state->drag_y - y;
        if (x == -1 && y == -1) {
            state->pressed = -1;
            state->tracking = FALSE;
        } else if (state->dragging || ABS(delta) >= 10) {
            state->dragging = TRUE;
            state->pressed = -1;
            state->focus = 0;
            state->scroll = CLAMP(state->drag_scroll + delta, 0, scroll_limit(state));
        }

        if (action == HEADUNIT_TOUCH_UP) {
            hit = contact_at(state, x, y);
            if (hit >= 0 && hit == state->pressed && !state->dragging)
                activate(state, hit);
            state->tracking = FALSE;
            state->pressed = -1;
        }
    } else if (action == HEADUNIT_TOUCH_UP) {
        if (hit >= 0 && hit == state->pressed)
            activate(state, hit);
        state->pressed = -1;
    }

    g_mutex_unlock(&shell->lock);
}

void
shell_scroll(Shell *shell, int rows)
{
    g_mutex_lock(&shell->lock);
    shell_state *state = &shell->state;
    if (state->page == PAGE_TELEPHONY) {
        state->tracking = FALSE;
        state->pressed = -1;
        state->focus = 0;
        state->scroll = CLAMP(state->scroll + rows * ROW_HEIGHT, 0, scroll_limit(state));
    }

    g_mutex_unlock(&shell->lock);
}

void
shell_key(Shell *shell, uint32_t keycode, int down)
{
    if (!down)
        return;

    g_mutex_lock(&shell->lock);
    shell_state *state = &shell->state;
    if (state->list_open && keycode == 4) {
        state->list_open = FALSE;
        state->pressed = -1;
        g_mutex_unlock(&shell->lock);
        return;
    }

    if (state->list_open && keycode >= 19 && keycode <= 22)
        state->list_open = FALSE;

    if (state->page == PAGE_DRAWER && state->focus >= FIRST_ROW &&
        (keycode == 19 || keycode == 20)) {
        int row = (state->focus - FIRST_ROW) / 4;
        if (keycode == 20 && row == 1)
            state->focus = 0;
        else
            state->focus += row ? -4 : 4;

        state->pressed = -1;
        g_mutex_unlock(&shell->lock);
        return;
    }

    int count = button_count(state->page);
    if (state->page == PAGE_CALENDAR && state->event_count <= AGENDA_ROWS)
        count -= 2;

    state->tracking = FALSE;
    if (state->page == PAGE_TELEPHONY && state->contacts.total &&
        (keycode == 19 || keycode == 20)) {
        int row = state->focus - FIRST_ROW;
        if (row < 0)
            row = state->scroll / ROW_HEIGHT;
        else
            row = CLAMP(row + (keycode == 19 ? -1 : 1), 0, (int)state->contacts.total - 1);
        state->focus = FIRST_ROW + row;
        state->scroll = CLAMP(state->scroll, (row + 1) * ROW_HEIGHT - LIST_HEIGHT,
                              row * ROW_HEIGHT);
        state->pressed = -1;
        g_mutex_unlock(&shell->lock);
        return;
    }

    if (state->page == PAGE_TELEPHONY && state->focus >= FIRST_ROW &&
        (keycode == 21 || keycode == 22))
        state->focus = 0;

    switch (keycode) {
    case 85:
        music_command(state->music, "PlayPause");
        break;
    case 87:
        music_command(state->music, "Next");
        break;
    case 88:
        music_command(state->music, "Previous");
        break;
    case 126:
        music_command(state->music, "Play");
        break;
    case 127:
        music_command(state->music, "Pause");
        break;
    case 3: /* Home */
        activate(state, 0);
        break;
    case 4: /* Back */
        if (state->page == PAGE_DRAWER) {
            activate(state, 0);
            break;
        }

        state->page = state->page == PAGE_CONFIRM ? PAGE_TELEPHONY : PAGE_HOME;
        state->focus = 0;
        break;
    case 19: /* Up */
    case 21: /* Left */
        state->focus = (state->focus + count - 1) % count;
        break;
    case 20: /* Down */
    case 22: /* Right */
        state->focus = (state->focus + 1) % count;
        break;
    case 23: /* D-pad center */
    case 62: /* Space */
    case 66: /* Enter */
        activate(state, state->focus);
        break;
    }

    state->pressed = -1;
    g_mutex_unlock(&shell->lock);
}

static void
set_color(cairo_t *cr, unsigned color)
{
    cairo_set_source_rgb(cr, ((color >> 16) & 255) / 255.0,
                         ((color >> 8) & 255) / 255.0,
                         (color & 255) / 255.0);
}

static void
rounded_path(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, G_PI * 1.5);
    cairo_close_path(cr);
}

static void
rounded_rect(cairo_t *cr, double x, double y, double w, double h,
             double r, unsigned color)
{
    rounded_path(cr, x, y, w, h, r);
    set_color(cr, color);
    cairo_fill(cr);
}

static void
text(cairo_t *cr, double x, double y, double size, unsigned color,
     const char *label, gboolean bold)
{
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                           bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    set_color(cr, color);
    cairo_move_to(cr, x, y);
    cairo_show_text(cr, label);
}

static void
center_text(cairo_t *cr, double x, double y, double size, unsigned color,
            const char *label)
{
    cairo_text_extents_t extents;
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    cairo_text_extents(cr, label, &extents);
    text(cr, x - extents.x_bearing - extents.width / 2,
         y - extents.y_bearing - extents.height / 2, size, color, label, FALSE);
}

static void
draw_map(cairo_t *cr, const shell_state *state, int x, int y, int w, int h)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;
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

static void
draw_notification_list(cairo_t *cr, const shell_state *state, const Motion *motion, double rows)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;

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
                                   g_strdup_printf("%s  ·  %s", app, item->title);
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
draw_sidebar(cairo_t *cr, const shell_state *state, const Motion *motion, double rows)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;

    double expand = motion->expansion;
    rounded_rect(cr, 864, 16, 400, 360 + 248 * expand, 32, card);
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

    if (expand < 1) {
        cairo_save(cr);
        cairo_translate(cr, 0, 248 * expand);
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
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;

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
}

static void
draw_telephony(cairo_t *cr, const shell_state *state)
{
    const CallInfo *call = &state->call;
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;
    const char *status = *call->error ? call->error : call->busy ? "Connecting…" : "";

    rounded_rect(cr, 16, 16, 1248, 608, 32, card);
    if (state->page == PAGE_TELEPHONY) {
        const ContactPage *page = &state->contacts;
        text(cr, 64, 90, 38, fg, "Contacts", TRUE);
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

            int index = FIRST_ROW + row;
            gboolean pressed = state->pressed == index;
            unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
            unsigned ink = state->light ? LIGHT_CARD : COLOR_BG;

            if (state->focus == index)
                rounded_rect(cr, 48, y, 1176, 92, 22, accent);

            rounded_rect(cr, 51, y + 3, 1170, 86, 19, pressed ? accent : fill);
            cairo_save(cr);
            cairo_rectangle(cr, 82, y + 4, 1070, 84);
            cairo_clip(cr);
            text(cr, 82, y + 40, 26, pressed ? ink : fg, contact->name, TRUE);
            text(cr, 82, y + 72, 21, pressed ? ink : dim, contact->number, FALSE);
            cairo_restore(cr);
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
        cairo_rectangle(cr, 70, 168, 1140, 100);
        cairo_clip(cr);
        center_text(cr, 640, 218, 46, fg, state->selected.name);
        cairo_restore(cr);
        center_text(cr, 640, 292, 32, dim, state->selected.number);
        center_text(cr, 640, 354, 22, accent, status);
        return;
    }

    const char *title = "In call";
    if (state->page == PAGE_RING)
        title = !strcmp(call->state, "waiting") ? "Call waiting" : "Incoming call";
    else if (!strcmp(call->state, "dialing"))
        title = "Dialing…";
    else if (!strcmp(call->state, "alerting"))
        title = "Ringing…";
    else if (!strcmp(call->state, "held"))
        title = "On hold";

    center_text(cr, 640, 156, 32, accent, title);
    center_text(cr, 640, 252, strlen(call->number) > 25 ? 32 : 56, fg, call->number);
    center_text(cr, 640, 332, 24, dim, status);
}

static void
weather_icon(cairo_t *cr, const char *icon, double x, double y, double size, unsigned color)
{
    gboolean clear = strstr(icon, "clear") != NULL;
    gboolean night = strstr(icon, "night") != NULL;
    gboolean rain = strstr(icon, "showers") || strstr(icon, "rain");
    gboolean snow = strstr(icon, "snow") != NULL;
    gboolean storm = strstr(icon, "storm") != NULL;
    gboolean fog = strstr(icon, "fog") != NULL;

    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, size / 100, size / 100);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 5);

    if (clear || strstr(icon, "few") || !*icon) {
        cairo_save(cr);
        if (!clear) {
            cairo_translate(cr, 17, -16);
            cairo_scale(cr, 0.76, 0.76);
        }

        if (night) {
            set_color(cr, color);
            cairo_move_to(cr, 8, -36);
            cairo_curve_to(cr, -51, -27, -32, 54, 25, 28);
            cairo_line_to(cr, 36, 15);
            cairo_curve_to(cr, -2, 27, -18, -12, 8, -36);
            cairo_fill(cr);
        } else {
            set_color(cr, color == COLOR_TEXT ? 0xffcf65 : color);
            cairo_arc(cr, 0, 0, 24, 0, 2 * G_PI);
            cairo_fill(cr);
            for (int i = 0; i < 8; i++) {
                cairo_move_to(cr, 0, -34);
                cairo_line_to(cr, 0, -43);
                cairo_rotate(cr, G_PI / 4);
            }

            cairo_stroke(cr);
        }
        cairo_restore(cr);
    }

    if (!clear) {
        set_color(cr, color);
        cairo_move_to(cr, -24, 17);
        cairo_curve_to(cr, -48, 17, -49, -15, -28, -18);
        cairo_curve_to(cr, -22, -45, 16, -45, 21, -17);
        cairo_curve_to(cr, 47, -20, 50, 17, 26, 17);
        cairo_close_path(cr);
        cairo_fill(cr);

        if (storm) {
            cairo_move_to(cr, 0, 12);
            cairo_line_to(cr, -12, 32);
            cairo_line_to(cr, 0, 32);
            cairo_line_to(cr, -5, 48);
            cairo_line_to(cr, 15, 24);
            cairo_line_to(cr, 3, 24);
            cairo_line_to(cr, 10, 12);
            cairo_fill(cr);
        } else if (fog) {
            cairo_move_to(cr, -28, 26);
            cairo_line_to(cr, 28, 26);
            cairo_move_to(cr, -19, 36);
            cairo_line_to(cr, 19, 36);
            cairo_stroke(cr);
        } else if (rain || snow) {
            for (int i = -1; i <= 1; i++) {
                if (snow) {
                    cairo_arc(cr, i * 21, i ? 28 : 36, 4, 0, 2 * G_PI);
                    cairo_fill(cr);
                } else {
                    cairo_move_to(cr, i * 21 + 3, 26);
                    cairo_line_to(cr, i * 21 - 3, 39);
                    cairo_stroke(cr);
                }
            }
        }
    }

    cairo_restore(cr);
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
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;

    rounded_rect(cr, 16, 16, 1248, 608, 32, card);
    if (!*w->temperature) {
        weather_icon(cr, w->icon, 640, 205, 140, fg);
        center_text(cr, 640, 330, 40, fg, *w->city ? w->city : "Weather");
        center_text(cr, 640, 404, 26, dim, *w->status ? w->status :
                    "Allow location access or save a city in GNOME Weather");
        return;
    }

    weather_label(cr, 64, 95, 636, 40, fg, w->city, TRUE);
    char subtitle[128];
    g_snprintf(subtitle, sizeof subtitle, "%s%s%s",
               w->saved ? "Saved location" : "Current location",
               *w->updated ? "  ·  " : "", w->updated);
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
        text(cr, x + 128, 444, 23, dim, slot->time, FALSE);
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
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;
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
        const char *message = !month ? "Loading calendars…" :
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
        text(cr, 780, y + 30, 20, accent, event->time, TRUE);
        weather_label(cr, 780, y + 65, 440, 24, fg, event->title, TRUE);
        weather_label(cr, 780, y + 95, 440, 19, dim,
                      *event->location ? event->location : event->source, FALSE);
    }

    if (state->event_count > AGENDA_ROWS) {
        g_snprintf(title, sizeof title, "%d–%d of %d", state->event_offset + 1,
                   MIN(state->event_count, state->event_offset + AGENDA_ROWS), state->event_count);
        center_text(cr, 990, 560, 19, dim, title);
    } else if (*month->status) {
        center_text(cr, 990, 560, 19, dim, month->status);
    }
}

static void
draw_settings(cairo_t *cr, const shell_state *state)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;

    rounded_rect(cr, 16, 16, 1248, 608, 32, card);
    text(cr, 64, 90, 38, fg, "Settings", TRUE);
    text(cr, 64, 158, 26, dim, "Display and privacy", FALSE);
    text(cr, 64, 390, 22, dim, "Connection", FALSE);
    text(cr, 64, 438, 26, fg, state->status, TRUE);
}

static void
transport(cairo_t *cr, shell_action action, gboolean playing)
{
    if (action == ACTION_PLAY) {
        if (playing) {
            rounded_path(cr, -13, -16, 9, 32, 3);
            rounded_path(cr, 4, -16, 9, 32, 3);
        } else {
            cairo_move_to(cr, -10, -17);
            cairo_line_to(cr, 17, 0);
            cairo_line_to(cr, -10, 17);
            cairo_close_path(cr);
        }

        cairo_fill(cr);
    } else {
        int d = action == ACTION_NEXT ? 1 : -1;
        cairo_set_line_width(cr, 5);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_move_to(cr, -6 * d, -13);
        cairo_line_to(cr, 7 * d, 0);
        cairo_line_to(cr, -6 * d, 13);
        cairo_stroke(cr);
    }
}

static void
draw_battery_clock(cairo_t *cr, const shell_state *state, unsigned fg)
{
    BatteryInfo info = battery_get_info(state->battery);
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree char *clock = g_date_time_format(now, "%H:%M");
    int baseline = info.available ? 12 : 0;

    if (info.available) {
        char percent[8];
        g_snprintf(percent, sizeof percent, "%d%%", info.percentage);
        center_text(cr, info.charging ? 24 : 19, -12, 18, fg, percent);

        unsigned color = fg;
        if (info.charging)
            color = fg == COLOR_TEXT ? 0x83e6af : fg == LIGHT_TEXT ? 0x11663d : fg;
        else if (info.percentage <= 15)
            color = fg == COLOR_TEXT ? 0xff948c : fg == LIGHT_TEXT ? 0xaa2727 : fg;

        cairo_save(cr);
        cairo_translate(cr, info.charging ? -49 : -41, -19);
        set_color(cr, color);
        cairo_set_line_width(cr, 2);
        rounded_path(cr, 0, 0, 25, 14, 3);
        cairo_stroke(cr);
        rounded_rect(cr, 27, 4, 3, 6, 1, color);
        if (info.percentage)
            rounded_rect(cr, 3, 3, MAX(1.0, 19.0 * info.percentage / 100), 8, 0.5, color);

        if (info.charging) {
            cairo_move_to(cr, 42, -3);
            cairo_line_to(cr, 33, 8);
            cairo_line_to(cr, 39, 8);
            cairo_line_to(cr, 36, 17);
            cairo_line_to(cr, 46, 5);
            cairo_line_to(cr, 40, 5);
            cairo_close_path(cr);
            cairo_fill(cr);
        }

        cairo_restore(cr);
    }

    set_color(cr, fg);
    cairo_set_line_width(cr, 1.8);
    rounded_path(cr, -42, baseline - 8, 17, 17, 3);
    cairo_move_to(cr, -42, baseline - 2);
    cairo_line_to(cr, -25, baseline - 2);

    for (int x = -38; x <= -29; x += 9) {
        cairo_move_to(cr, x, baseline - 11);
        cairo_line_to(cr, x, baseline - 5);
    }

    cairo_stroke(cr);
    center_text(cr, 12, baseline, 21, fg, clock);
}

static void
draw_bell(cairo_t *cr, unsigned fg, unsigned fill, gboolean recent)
{
    set_color(cr, fg);
    cairo_set_line_width(cr, 2.6);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, 0, -16);
    cairo_line_to(cr, 0, -13);
    cairo_move_to(cr, -14, 9);
    cairo_curve_to(cr, -8, 3, -13, -13, 0, -13);
    cairo_curve_to(cr, 13, -13, 8, 3, 14, 9);
    cairo_close_path(cr);
    cairo_move_to(cr, -4, 14);
    cairo_curve_to(cr, -2, 17, 2, 17, 4, 14);
    cairo_stroke(cr);

    if (recent) {
        set_color(cr, fill);
        cairo_arc(cr, 11, -11, 8, 0, 2 * G_PI);
        cairo_fill(cr);
        set_color(cr, 0xff795e);
        cairo_arc(cr, 11, -11, 5, 0, 2 * G_PI);
        cairo_fill(cr);
    }
}

static void
draw_app_icon(cairo_t *cr, const shell_state *state, shell_action action, unsigned fg, unsigned fill)
{
    set_color(cr, fg);
    cairo_set_line_width(cr, 3);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);

    switch (action) {
    case ACTION_LAUNCHER:
        for (int y = -12; y <= 12; y += 12) {
            for (int x = -12; x <= 12; x += 12) {
                cairo_arc(cr, x, y, 4.5, 0, 2 * G_PI);
                cairo_fill(cr);
            }
        }

        break;
    case ACTION_NAVIGATION:
        cairo_move_to(cr, 0, -18);
        cairo_line_to(cr, 16, 16);
        cairo_line_to(cr, 0, 9);
        cairo_line_to(cr, -16, 16);
        cairo_close_path(cr);
        cairo_fill(cr);
        break;
    case ACTION_MEDIA:
        cairo_move_to(cr, -9, 10);
        cairo_line_to(cr, -9, -11);
        cairo_line_to(cr, 13, -16);
        cairo_line_to(cr, 13, 6);
        cairo_stroke(cr);
        cairo_move_to(cr, -9, -7);
        cairo_line_to(cr, 13, -12);
        cairo_stroke(cr);
        rounded_rect(cr, -18, 6, 11, 10, 5, fg);
        rounded_rect(cr, 4, 2, 11, 10, 5, fg);
        break;
    case ACTION_TELEPHONY:
        cairo_move_to(cr, -16, -13);
        cairo_curve_to(cr, -17, -6, 4, 18, 13, 16);
        cairo_line_to(cr, 17, 10);
        cairo_line_to(cr, 8, 4);
        cairo_line_to(cr, 4, 7);
        cairo_curve_to(cr, 0, 5, -5, 0, -7, -4);
        cairo_line_to(cr, -4, -8);
        cairo_line_to(cr, -10, -17);
        cairo_close_path(cr);
        cairo_fill_preserve(cr);
        cairo_stroke(cr);
        break;
    case ACTION_WEATHER:
        weather_icon(cr, "weather-few-clouds", 0, 0, 40, fg);
        break;
    case ACTION_NOTIFICATIONS:
        draw_bell(cr, fg, fill, state->note.count > 0);
        break;
    case ACTION_CALENDAR:
        rounded_path(cr, -15, -13, 30, 29, 5);
        cairo_move_to(cr, -15, -5);
        cairo_line_to(cr, 15, -5);
        for (int x = -8; x <= 8; x += 16) {
            cairo_move_to(cr, x, -17);
            cairo_line_to(cr, x, -10);
        }
        cairo_stroke(cr);
        for (int x = -8; x <= 8; x += 8)
            rounded_rect(cr, x - 2, 3, 4, 4, 1, fg);
        break;
    case ACTION_BATTERY:
        rounded_path(cr, -17, -10, 30, 20, 4);
        cairo_stroke(cr);
        rounded_rect(cr, 16, -5, 3, 10, 1, fg);
        rounded_rect(cr, -13, -6, 16, 12, 1, fg);
        break;
    case ACTION_SETTINGS:
        for (int i = 0; i < 8; i++) {
            rounded_rect(cr, -3, -18, 6, 9, 1.5, fg);
            cairo_rotate(cr, G_PI / 4);
        }

        cairo_arc(cr, 0, 0, 14, 0, 2 * G_PI);
        cairo_fill(cr);
        set_color(cr, fill);
        cairo_arc(cr, 0, 0, 6, 0, 2 * G_PI);
        cairo_fill(cr);
        break;
    default:
        break;
    }
}

static void
draw_power(cairo_t *cr, const shell_state *state)
{
    BatteryInfo info = battery_get_info(state->battery);
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;
    char level[16] = "—";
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

static void
draw_button(cairo_t *cr, const shell_state *state, int index)
{
    const shell_button *b = get_button(state->page, index);
    shell_button shifted;
    if (state->page == PAGE_HOME && state->list_hidden && index >= FIRST_ROW) {
        shifted = *b;
        shifted.y += 248;
        b = &shifted;
    }

    unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    if (b->action == ACTION_EVENTS_PREV || b->action == ACTION_EVENTS_NEXT) {
        if (state->event_count <= AGENDA_ROWS)
            return;

        if ((b->action == ACTION_EVENTS_PREV && !state->event_offset) ||
            (b->action == ACTION_EVENTS_NEXT && state->event_offset + AGENDA_ROWS >= state->event_count))
            fg = state->light ? LIGHT_DIM : COLOR_DIM;
    }

    shell_action action = button_action(state, index, b);
    gboolean tile = state->page == PAGE_DRAWER && index >= FIRST_ROW;
    gboolean selected = FALSE;
    if (index < FIRST_ROW)
        selected = (action == ACTION_LAUNCHER && state->page == PAGE_DRAWER) ||
                   (action == ACTION_NAVIGATION && (state->page == PAGE_HOME || state->page == PAGE_NAVIGATION)) ||
                   (action == ACTION_MEDIA && state->page == PAGE_MEDIA) ||
                   (action == ACTION_SETTINGS && state->page == PAGE_SETTINGS) ||
                   (action == ACTION_BATTERY && state->page == PAGE_BATTERY) ||
                   (action == ACTION_TELEPHONY && state->page >= PAGE_TELEPHONY && state->page <= PAGE_RING) ||
                   (action == ACTION_WEATHER && state->page == PAGE_WEATHER) ||
                   (action == ACTION_CALENDAR && state->page == PAGE_CALENDAR) ||
                   (action == ACTION_NOTIFICATIONS && (state->page == PAGE_HOME ? !state->list_hidden : state->list_open));

    gboolean control = b->action >= ACTION_PREVIOUS && b->action <= ACTION_NEXT;
    gboolean primary = selected || b->action == ACTION_PLAY;
    int radius = tile ? 54 : action == ACTION_LAUNCHER ? 20 : b->h / 2;
    if (tile) {
        static const unsigned colors[] = {
            0x2669cc, 0xac427e, 0x11805e, 0x356797,
            0x6955ba, 0xb44c34, 0x157477, 0x495d74
        };

        fill = colors[index - FIRST_ROW];
        fg = 0xffffff;
    }

    if (primary || index == state->pressed) {
        fill = accent;
        fg = state->light ? LIGHT_CARD : COLOR_BG;
    }

    if (!call_enabled(state, b)) {
        fg = state->light ? LIGHT_DIM : COLOR_DIM;
    } else if (b->action == ACTION_DIAL || b->action == ACTION_ANSWER ||
               b->action == ACTION_HANGUP) {
        fill = b->action == ACTION_HANGUP ? 0xb83342 : 0x10754b;
        fg = 0xffffff;
    }

    if (index == state->pressed)
        fill = state->light ? 0x28445d : 0xe0f6ff;
    if (index == state->focus && !selected)
        rounded_rect(cr, b->x - 4, b->y - 4, b->w + 8, b->h + 8, radius + 4,
                     primary ? (state->light ? LIGHT_TEXT : COLOR_TEXT) : accent);
    rounded_rect(cr, b->x, b->y, b->w, b->h, radius, fill);
    cairo_save(cr);
    cairo_translate(cr, b->x + b->w / 2, b->y + b->h / 2);
    set_color(cr, fg);

    if (tile || (index >= 0 && index <= (int)G_N_ELEMENTS(state->recent))) {
        if (tile)
            cairo_scale(cr, 2.6, 2.6);
        draw_app_icon(cr, state, action, fg, fill);
    } else if (b->action == ACTION_CALENDAR) {
        draw_battery_clock(cr, state, fg);
    } else if (b->action >= ACTION_MONTH_PREV && b->action <= ACTION_DAY_NEXT) {
        gboolean prev = b->action == ACTION_MONTH_PREV || b->action == ACTION_DAY_PREV;
        transport(cr, prev ? ACTION_PREVIOUS : ACTION_NEXT, FALSE);
    } else if (b->action == ACTION_NOTIFICATIONS) {
        draw_bell(cr, fg, fill, state->note.count > 0);
    } else if (b->action == ACTION_WEATHER) {
        const WeatherInfo *w = weather_get_info(state->weather);
        if (*w->temperature) {
            weather_icon(cr, w->icon, -35, 0, 32, fg);
            center_text(cr, 15, 0, 18, fg, w->temperature);
        } else {
            draw_app_icon(cr, state, ACTION_WEATHER, fg, fill);
        }
    } else if (control) {
        transport(cr, b->action, state->info.playing);
    } else {
        const char *label = b->label;
        if (b->action == ACTION_THEME && state->light)
            label = "Dark theme";
        if (b->action == ACTION_PRIVACY && state->hidden)
            label = "Show message text";
        center_text(cr, 0, 0, 22, fg, label);
    }

    cairo_restore(cr);
}

static void
draw_banner(cairo_t *cr, const shell_state *state, const NotificationItem *note)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;

    cairo_save(cr);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.23);
    rounded_path(cr, 48, 45, 680, 142, 28);
    cairo_fill(cr);
    rounded_rect(cr, 48, 38, 680, 142, 28, card);
    rounded_rect(cr, 66, 62, 6, 94, 3, accent);
    cairo_rectangle(cr, 86, 40, 615, 138);
    cairo_clip(cr);
    text(cr, 90, 76, 19, accent, *note->app ? note->app : "Notification", TRUE);
    text(cr, 90, 118, 27, fg, state->hidden ? "New notification" : note->title, TRUE);
    text(cr, 90, 154, 22, dim, state->hidden ? "Message hidden" : note->body, FALSE);
    cairo_restore(cr);
}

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
    cairo_translate(cr, 0, offset);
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

void
shell_render(Shell *shell, cairo_surface_t *surface)
{
    g_mutex_lock(&shell->lock);
    shell_state *live = &shell->state;
    CallInfo previous = live->call;
    telephony_update(live->telephony, live->request, &live->selected, &live->call);

    if (live->page == PAGE_TELEPHONY || live->page == PAGE_CONFIRM) {
        guint revision = live->contacts.revision;
        live->contacts.offset = live->scroll / ROW_HEIGHT;
        telephony_contacts(live->telephony, &live->contacts);
        live->scroll = MIN(live->scroll, scroll_limit(live));

        if (live->contacts.total && live->contacts.offset != (guint)(live->scroll / ROW_HEIGHT)) {
            live->contacts.offset = live->scroll / ROW_HEIGHT;
            telephony_contacts(live->telephony, &live->contacts);
        }

        if (revision != live->contacts.revision || !live->contacts.total) {
            live->tracking = FALSE;
            if (live->focus >= FIRST_ROW)
                live->focus = 0;

            if (live->page == PAGE_CONFIRM) {
                live->page = PAGE_TELEPHONY;
                live->focus = 0;
                live->pressed = -1;
            } else if (live->pressed >= (int)G_N_ELEMENTS(dock)) {
                live->pressed = -1;
            }
        }
    }

    live->request = CALL_NONE;
    shell_page target = call_page(&live->call);
    if (live->page == PAGE_CONFIRM && target == PAGE_TELEPHONY)
        target = PAGE_CONFIRM;

    gboolean changed = strcmp(previous.path, live->call.path) != 0 ||
                       previous.serial != live->call.serial ||
                       previous.generation != live->call.generation;
    gboolean incoming = target == PAGE_RING && (changed || call_page(&previous) != PAGE_RING);

    if (incoming || (live->page >= PAGE_TELEPHONY && live->page <= PAGE_RING &&
                     (live->page != target || changed))) {
        live->tracking = FALSE;
        live->list_open = FALSE;
        live->page = target;
        live->pressed = -1;
        live->focus = 0;
    }

    if (live->page == PAGE_CALENDAR) {
        live->month = calendar_update(live->calendar, &live->date);
        int index = g_date_get_day(&live->date) - 1;
        GPtrArray *events = live->month ? live->month->days[index] : NULL;
        live->event_count = events ? events->len : 0;
        if (live->event_offset >= live->event_count)
            live->event_offset = 0;
    }

    notifications_snapshot(live->notifications, &live->note);
    shell_state state = shell->state;
    g_mutex_unlock(&shell->lock);

    music_snapshot(state.music, &state.info);
    Motion *motion = &shell->motion;
    gint64 now = g_get_monotonic_time();
    update_motion(motion, &state, surface, now);
    double sx = cairo_image_surface_get_width(surface) / (double)SHELL_WIDTH;
    double sy = cairo_image_surface_get_height(surface) / (double)SHELL_HEIGHT;
    double t = progress(now, motion->page_start, 260);
    double remaining = 1 - t;
    double rows = progress(now, motion->rows_start, 180);
    gboolean map = (motion->from == PAGE_HOME && state.page == PAGE_NAVIGATION) ||
                   (motion->from == PAGE_NAVIGATION && state.page == PAGE_HOME);
    cairo_t *cr = cairo_create(motion->frame);
    cairo_scale(cr, sx, sy);
    set_color(cr, state.light ? LIGHT_BG : COLOR_BG);
    cairo_paint(cr);
    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, SHELL_WIDTH, 634);
    cairo_clip(cr);

    if (map && t < 1) {
        double shift = 416 * (state.page == PAGE_HOME ? remaining : t);
        draw_map(cr, &state, 16, 16, 832 + (int)shift, 608);
        cairo_translate(cr, shift, 0);
        draw_sidebar(cr, &state, motion, rows);
        state.page = PAGE_HOME;
        for (int i = FIRST_ROW; i < button_count(PAGE_HOME); i++)
            animated_button(cr, &state, motion, i, now);

        state.page = motion->page;
    } else {
        if (state.page == PAGE_DRAWER) {
            cairo_translate(cr, 0, remaining * 85);
            scale_at(cr, 640, 320, 1 - remaining * 0.09);
        } else if (motion->from != state.page) {
            cairo_translate(cr, 0, remaining * 26);
            scale_at(cr, 640, 320, 1 - remaining * 0.035);
        }

        switch (state.page) {
        case PAGE_HOME:
            draw_map(cr, &state, 16, 16, 832, 608);
            draw_sidebar(cr, &state, motion, rows);
            break;
        case PAGE_MEDIA:
            draw_media(cr, &state);
            break;
        case PAGE_DRAWER:
            break;
        case PAGE_BATTERY:
            draw_power(cr, &state);
            break;
        case PAGE_NAVIGATION:
            draw_map(cr, &state, 16, 16, 1248, 608);
            break;
        case PAGE_TELEPHONY:
        case PAGE_CONFIRM:
        case PAGE_RING:
        case PAGE_LINE:
            draw_telephony(cr, &state);
            break;
        case PAGE_CALENDAR:
            draw_calendar(cr, &state);
            break;
        case PAGE_WEATHER:
            draw_weather(cr, &state);
            break;
        case PAGE_SETTINGS:
            draw_settings(cr, &state);
            break;
        }

        for (int i = FIRST_ROW; i < button_count(state.page); i++) {
            cairo_save(cr);
            if (state.page == PAGE_DRAWER && t < 1) {
                const shell_button *b = get_button(state.page, i);
                double delay = (i - FIRST_ROW) * 5500;
                double p = progress(now, motion->page_start + (gint64)delay, 220);
                scale_at(cr, b->x + b->w / 2, b->y + b->h / 2, 0.8 + 0.2 * p);
            }

            animated_button(cr, &state, motion, i, now);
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
        } else if (motion->from != state.page) {
            cairo_translate(cr, 0, -24 * t);
        }

        cairo_scale(cr, 1 / sx, 1 / sy);
        cairo_set_source_surface(cr, motion->outgoing, 0, 0);
        cairo_paint_with_alpha(cr, remaining);
        cairo_restore(cr);
    }

    cairo_destroy(cr);
    cr = cairo_create(surface);
    cairo_set_source_surface(cr, motion->frame, 0, 0);
    cairo_paint(cr);
    cairo_scale(cr, sx, sy);

    for (int i = 0; i < FIRST_ROW; i++)
        animated_button(cr, &state, motion, i, now);

    double overlay = overlay_position(motion, now);
    if (overlay > 0) {
        cairo_save(cr);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.38 * overlay);
        cairo_rectangle(cr, 0, 0, SHELL_WIDTH, 634);
        cairo_clip(cr);
        cairo_paint(cr);
        cairo_translate(cr, 0, (1 - overlay) * 42);
        scale_at(cr, 1080, 624, 0.92 + 0.08 * overlay);
        cairo_rectangle(cr, 864, 392, 400, 232);
        cairo_clip(cr);
        if (overlay < 1)
            cairo_push_group(cr);

        draw_notification_list(cr, &state, motion, rows);
        if (overlay < 1)
            paint_layer(cr, overlay);

        cairo_restore(cr);
    }

    double enter = progress(now, motion->banner_start, 230);
    double leave = progress(now, motion->banner_start, 155);
    if (motion->banner.serial) {
        g_mutex_lock(&shell->lock);
        live->banner_y = 38 + (enter - 1) * 76;
        g_mutex_unlock(&shell->lock);
    }

    animate_banner(cr, &state, &motion->leaving, -62 * leave, 1 - leave);
    animate_banner(cr, &state, &motion->banner, (enter - 1) * 76, enter);

    cairo_destroy(cr);
    cairo_surface_flush(surface);
}
