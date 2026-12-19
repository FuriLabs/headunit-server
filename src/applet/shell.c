/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "animation.h"
#include "settings.h"

#include <math.h>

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
    { 60, 94, 200, 200, NULL, ACTION_NAVIGATION },
    { 300, 94, 200, 200, NULL, ACTION_MEDIA },
    { 540, 94, 200, 200, NULL, ACTION_TELEPHONY },
    { 780, 94, 200, 200, NULL, ACTION_WEATHER },
    { 1020, 94, 200, 200, NULL, ACTION_MOTION },
    { 180, 346, 200, 200, NULL, ACTION_CALENDAR },
    { 420, 346, 200, 200, NULL, ACTION_NOTIFICATIONS },
    { 660, 346, 200, 200, NULL, ACTION_BATTERY },
    { 900, 346, 200, 200, NULL, ACTION_SETTINGS }
};

static const shell_button calendar_buttons[] = {
    { 380, 46, 110, 68, "Today", ACTION_TODAY },
    { 504, 46, 78, 68, NULL, ACTION_MONTH_PREV },
    { 596, 46, 78, 68, NULL, ACTION_MONTH_NEXT },
    { 1070, 46, 78, 68, NULL, ACTION_DAY_PREV },
    { 1162, 46, 78, 68, NULL, ACTION_DAY_NEXT },
    { 740, 528, 138, 64, "Earlier", ACTION_EVENTS_PREV },
    { 1102, 528, 138, 64, "Later", ACTION_EVENTS_NEXT }
};

G_STATIC_ASSERT(G_N_ELEMENTS(dock) == FIRST_ROW);

G_STATIC_ASSERT(CONTACT_PAGE_SIZE >= LIST_HEIGHT / ROW_HEIGHT + 1);

static const shell_button phone_tabs[] = {
    { 48, 40, 222, 64, "Contacts", ACTION_CONTACTS },
    { 286, 40, 222, 64, "Recents", ACTION_RECENTS }
};

G_STATIC_ASSERT(FIRST_ROW + G_N_ELEMENTS(phone_tabs) == PHONE_ROW);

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

static const shell_button home_call_buttons[] = {
    { 884, 270, 164, 70, "Details", ACTION_TELEPHONY },
    { 1064, 270, 180, 70, "End call", ACTION_HANGUP }
};

static const shell_button home_ring_buttons[] = {
    { 884, 270, 164, 70, "Answer", ACTION_ANSWER },
    { 1064, 270, 180, 70, "Decline", ACTION_HANGUP }
};

static const shell_button media_buttons[] = {
    { 540, 390, 180, 84, NULL, ACTION_PREVIOUS },
    { 740, 390, 180, 84, NULL, ACTION_PLAY },
    { 940, 390, 180, 84, NULL, ACTION_NEXT }
};

static shell_page
call_page(const CallInfo *info)
{
    if (!strcmp(info->state, "incoming") || !strcmp(info->state, "waiting"))
        return PAGE_RING;
    return *info->path ? PAGE_LINE : PAGE_TELEPHONY;
}

static int
page_buttons(const shell_state *state, const shell_button **buttons)
{
    shell_page page = state->page;
    switch (page) {
    case PAGE_DRAWER:
        *buttons = apps;
        return G_N_ELEMENTS(apps);
    case PAGE_CALENDAR:
        *buttons = calendar_buttons;
        return G_N_ELEMENTS(calendar_buttons);
    case PAGE_TELEPHONY:
        *buttons = phone_tabs;
        return G_N_ELEMENTS(phone_tabs);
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
        if (call_page(&state->call) == PAGE_RING) {
            *buttons = home_ring_buttons;
            return G_N_ELEMENTS(home_ring_buttons);
        }

        if (*state->call.path) {
            *buttons = home_call_buttons;
            return G_N_ELEMENTS(home_call_buttons);
        }

        *buttons = home_buttons;
        return G_N_ELEMENTS(home_buttons);
    case PAGE_MEDIA:
        *buttons = media_buttons;
        return G_N_ELEMENTS(media_buttons);
    case PAGE_SETTINGS:
    case PAGE_DRIVING:
    case PAGE_ABOUT:
        return settings_buttons(page, buttons);
    default:
        *buttons = NULL;
        return 0;
    }
}

const shell_button *
get_button(const shell_state *state, int index)
{
    const shell_button *buttons;
    int count = page_buttons(state, &buttons);

    if (index < 0)
        return NULL;
    if (index < (int)G_N_ELEMENTS(dock))
        return &dock[index];

    index -= G_N_ELEMENTS(dock);
    return index < count ? &buttons[index] : NULL;
}

int
button_count(const shell_state *state)
{
    const shell_button *buttons;
    return G_N_ELEMENTS(dock) + page_buttons(state, &buttons);
}

static int
hit_button(const shell_state *state, int x, int y)
{
    for (int i = 0; i < button_count(state); i++) {
        const shell_button *button = get_button(state, i);
        if (x >= button->x && x < button->x + button->w &&
            y >= button->y && y < button->y + button->h)
            return i;
    }

    return -1;
}

gboolean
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

int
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
    return row < (int)state->contacts.total ? PHONE_ROW + row : -1;
}

int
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

shell_action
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

    if (state->page == PAGE_TELEPHONY && index >= PHONE_ROW) {
        int row = index - PHONE_ROW - (int)state->contacts.offset;
        if (row < 0 || row >= CONTACT_PAGE_SIZE || !*state->contacts.rows[row].number ||
            state->call.busy || state->request != CALL_NONE)
            return;

        state->selected = state->contacts.rows[row];
        state->page = PAGE_CONFIRM;
        state->focus = FIRST_ROW;
        return;
    }

    const shell_button *button = get_button(state, index);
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
    case ACTION_CONTACTS:
    case ACTION_RECENTS:
        if (state->recents != (action == ACTION_RECENTS)) {
            state->recents = action == ACTION_RECENTS;
            state->scroll = 0;
            state->tracking = FALSE;
            state->contacts = (ContactPage){ 0 };
        }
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
    case ACTION_MOTION:
        state->page = PAGE_MOTION;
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
    case ACTION_SECTION:
    case ACTION_THEME:
    case ACTION_ACCENT:
    case ACTION_DRIVING:
    case ACTION_WALLPAPER:
    case ACTION_PRIVACY:
        settings_activate(state, index - FIRST_ROW);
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

    settings_init(&shell->state);
    shell->state.telephony = telephony_new();
    shell->state.battery = battery_new();
    shell->state.map = map_new();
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

    g_clear_pointer(&shell->damage.target, cairo_surface_destroy);
    g_clear_pointer(&shell->damage.previous.info.art, cairo_surface_destroy);
    g_clear_pointer(&shell->damage.page, cairo_region_destroy);
    g_clear_pointer(&shell->damage.output, cairo_region_destroy);
    g_clear_pointer(&shell->motion.frame, cairo_surface_destroy);
    g_clear_pointer(&shell->motion.outgoing, cairo_surface_destroy);
    settings_free(&shell->state);
    notifications_free(shell->state.notifications);
    telephony_free(shell->state.telephony);
    map_free(shell->state.map);
    location_free(shell->state.location);
    battery_free(shell->state.battery);
    calendar_free(shell->state.calendar);
    weather_free(shell->state.weather);
    music_free(shell->state.music);
    g_mutex_clear(&shell->lock);
    g_free(shell);
}

void
shell_suspend(Shell *shell)
{
    g_mutex_lock(&shell->lock);
    g_clear_pointer(&shell->state.location, location_free);
    shell->state.map_touching = FALSE;
    map_suspend(shell->state.map);
    g_mutex_unlock(&shell->lock);
}

void
shell_set_status(Shell *shell, const char *status)
{
    g_mutex_lock(&shell->lock);
    g_strlcpy(shell->state.status, status, sizeof shell->state.status);
    g_mutex_unlock(&shell->lock);
}

gboolean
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
    int side_x = state->right_hand ? x + 848 : x;
    if (state->page == PAGE_HOME && !state->list_open)
        side_x = x - SIDEBAR_OFFSET(state->right_hand);

    int banner_x = state->right_hand ? x - 504 : x;
    int target = visible ? notification_hit(side_x, y) : 0;
    if (banner_visible(state) && banner_x >= 48 && banner_x < 728 && y >= state->banner_y && y < state->banner_y + 142)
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

    int map_width = state->page == PAGE_HOME ? SHELL_WIDTH - SIDEBAR_WIDTH : SHELL_WIDTH;
    int map_x = x - (state->right_hand ? SHELL_WIDTH - map_width : 0);
    if (action == HEADUNIT_TOUCH_DOWN)
        state->map_touching = (state->page == PAGE_HOME || state->page == PAGE_NAVIGATION) &&
                              map_x >= 0 && map_x < map_width && y >= 0 && y < DASHBOARD_HEIGHT;

    if (state->map_touching) {
        map_touch(state->map, action, map_x, y, map_width);
        if (action == HEADUNIT_TOUCH_UP)
            state->map_touching = FALSE;

        g_mutex_unlock(&shell->lock);
        return;
    }

    int button_y = y;
    if (state->page == PAGE_HOME && state->list_hidden && y < 638)
        button_y -= 248;

    int button_x = state->page == PAGE_HOME && y < 638 ? side_x : x;
    int hit = hit_button(state, button_x, button_y);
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
        int index = state->focus - FIRST_ROW;
        if (index < 5)
            state->focus = FIRST_ROW + 5 + MIN(index, 3);
        else
            state->focus = keycode == 20 ? 0 : state->focus - 5;

        state->pressed = -1;
        g_mutex_unlock(&shell->lock);
        return;
    }

    int count = button_count(state);
    if (state->page == PAGE_CALENDAR && state->event_count <= AGENDA_ROWS)
        count -= 2;

    state->tracking = FALSE;
    if (state->page == PAGE_TELEPHONY && state->contacts.total &&
        (keycode == 19 || keycode == 20)) {
        int row = state->focus - PHONE_ROW;
        if (row == 0 && keycode == 19) {
            state->focus = FIRST_ROW + state->recents;
            state->pressed = -1;
            g_mutex_unlock(&shell->lock);
            return;
        }

        if (row < 0)
            row = state->scroll / ROW_HEIGHT;
        else
            row = CLAMP(row + (keycode == 19 ? -1 : 1), 0, (int)state->contacts.total - 1);

        state->focus = PHONE_ROW + row;
        state->scroll = CLAMP(state->scroll, (row + 1) * ROW_HEIGHT - LIST_HEIGHT,
                              row * ROW_HEIGHT);
        state->pressed = -1;
        g_mutex_unlock(&shell->lock);
        return;
    }

    if (state->page == PAGE_TELEPHONY && state->focus >= PHONE_ROW &&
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
        if (state->page == PAGE_DRIVING || state->page == PAGE_ABOUT) {
            state->page = PAGE_SETTINGS;
            state->focus = FIRST_ROW;
            break;
        }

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

const cairo_region_t *
shell_render(Shell *shell, cairo_surface_t *surface)
{
    g_mutex_lock(&shell->lock);
    shell_state *live = &shell->state;
    CallInfo previous = live->call;
    telephony_update(live->telephony, live->request, &live->selected, &live->call);

    if (live->page == PAGE_TELEPHONY || live->page == PAGE_CONFIRM) {
        guint revision = live->contacts.revision;
        live->contacts.offset = live->scroll / ROW_HEIGHT;
        telephony_contacts(live->telephony, live->recents, &live->contacts);
        live->scroll = MIN(live->scroll, scroll_limit(live));

        if (live->contacts.total && live->contacts.offset != (guint)(live->scroll / ROW_HEIGHT)) {
            live->contacts.offset = live->scroll / ROW_HEIGHT;
            telephony_contacts(live->telephony, live->recents, &live->contacts);
        }

        if (revision != live->contacts.revision || !live->contacts.total) {
            live->tracking = FALSE;
            if (live->focus >= PHONE_ROW)
                live->focus = 0;

            if (live->page == PAGE_CONFIRM) {
                live->page = PAGE_TELEPHONY;
                live->focus = 0;
                live->pressed = -1;
            } else if (live->pressed >= PHONE_ROW) {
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

    if (live->page == PAGE_HOME && (changed || call_page(&previous) != target)) {
        live->pressed = -1;
        if (live->focus >= FIRST_ROW)
            live->focus = 0;
    }

    if (incoming || (live->page >= PAGE_TELEPHONY && live->page <= PAGE_RING &&
                     (live->page != target || changed))) {
        live->tracking = FALSE;
        live->list_open = FALSE;
        if (target == PAGE_LINE && live->page != PAGE_LINE)
            target = PAGE_HOME;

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

    gboolean show_map = live->page == PAGE_HOME || live->page == PAGE_NAVIGATION;
    if (live->page == PAGE_MOTION || show_map || map_navigating(live->map)) {
        if (!live->location)
            live->location = location_new(LOCATION_EXACT, NULL, NULL);

        live->readings = location_read(live->location);
    } else {
        g_clear_pointer(&live->location, location_free);
        live->readings = (LocationInfo){0};
    }

    settings_update(live);
    live->width = cairo_image_surface_get_width(surface);
    live->height = cairo_image_surface_get_height(surface);
    notifications_snapshot(live->notifications, &live->note);
    shell_state state = shell->state;
    g_mutex_unlock(&shell->lock);

    state.map_revision = map_update(state.map, &state.readings, show_map, state.light, state.clock_12h);
    music_snapshot(state.music, &state.info);
    animation_render(shell, &state, surface);
    return shell->damage.output;
}

static void
shell_pinch(Shell *shell, double scale)
{
    g_mutex_lock(&shell->lock);
    shell_state *state = &shell->state;
    if (state->map_touching && (state->page == PAGE_HOME || state->page == PAGE_NAVIGATION))
        map_pinch(state->map, scale);
    g_mutex_unlock(&shell->lock);
}

static double
span(const ShellTouches *touches)
{
    return hypot(touches->x[1] - touches->x[0], touches->y[1] - touches->y[0]);
}

void
shell_finger(Shell *shell, ShellTouches *touches, headunit_touch_action action,
             int64_t id, int x, int y)
{
    unsigned i = 0;
    while (i < touches->count && touches->id[i] != id)
        i++;

    if (action == HEADUNIT_TOUCH_DOWN) {
        if (i < touches->count || i >= 2)
            return;

        touches->id[i] = id;
        touches->count++;
        if (i == 1) {
            touches->pinching = TRUE;
            shell_pinch(shell, 1.0);
        }
    } else if (i == touches->count) {
        return;
    }

    double previous = span(touches);
    touches->x[i] = x;
    touches->y[i] = y;
    if (!touches->pinching) {
        shell_touch(shell, action, x, y);
    } else if (action == HEADUNIT_TOUCH_MOVE && touches->count == 2) {
        double current = span(touches);
        if (previous >= 12 && current >= 12)
            shell_pinch(shell, CLAMP(current / previous, 0.5, 2.0));
    }

    if (action == HEADUNIT_TOUCH_UP) {
        unsigned last = --touches->count;
        touches->id[i] = touches->id[last];
        touches->x[i] = touches->x[last];
        touches->y[i] = touches->y[last];
        if (!last && touches->pinching) {
            shell_touch(shell, HEADUNIT_TOUCH_UP, -1, -1);
            touches->pinching = FALSE;
        }
    }
}
