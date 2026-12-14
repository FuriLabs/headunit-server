/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "calendar.h"

#define LIBICAL_GLIB_UNSTABLE_API 1
#include <libecal/libecal.h>

struct calendar {
    GTask *task;
    CalendarMonth *month;
    guint key;
    gint64 refresh;
};

typedef struct {
    CalendarMonth *month;
    GDateTime *first;
    GDateTime *end;
    const char *source;
    guint color;
} EventQuery;

static void
event_free(gpointer data)
{
    CalendarEvent *event = data;
    g_free(event->title);
    g_free(event->location);
    g_free(event->source);
    g_free(event->time);
    g_free(event);
}

static void
month_free(gpointer data)
{
    CalendarMonth *month = data;

    for (guint i = 0; i < G_N_ELEMENTS(month->days); i++)
        g_clear_pointer(&month->days[i], g_ptr_array_unref);

    g_free(month);
}

static gint
compare_events(gconstpointer a, gconstpointer b)
{
    const CalendarEvent *left = *(CalendarEvent * const *)a;
    const CalendarEvent *right = *(CalendarEvent * const *)b;

    if (left->all_day != right->all_day)
        return left->all_day ? -1 : 1;
    if (left->start != right->start)
        return left->start < right->start ? -1 : 1;

    return g_utf8_collate(left->title, right->title);
}

static GDateTime *
local_time(ICalTime *value)
{
    if (!value || i_cal_time_is_null_time(value))
        return NULL;

    ICalTimezone *zone = i_cal_time_get_timezone(value);
    if (zone && !i_cal_time_is_date(value))
        return g_date_time_new_from_unix_local(i_cal_time_as_timet_with_zone(value, zone));

    return g_date_time_new_local(i_cal_time_get_year(value),
                                 i_cal_time_get_month(value),
                                 i_cal_time_get_day(value),
                                 i_cal_time_get_hour(value),
                                 i_cal_time_get_minute(value),
                                 i_cal_time_get_second(value));
}

static char *
event_text(const char *value)
{
    char *text = g_utf8_make_valid(value ? value : "", -1);
    return g_strdelimit(text, "\r\n\t", ' ');
}

static gboolean
add_instance(ICalComponent *component, ICalTime *start, ICalTime *end,
             gpointer data, GCancellable *cancel, GError **error)
{
    EventQuery *query = data;
    (void)error;

    if (g_cancellable_is_cancelled(cancel))
        return FALSE;
    if (i_cal_component_get_status(component) == I_CAL_STATUS_CANCELLED)
        return TRUE;

    g_autoptr(GDateTime) from = local_time(start);
    g_autoptr(GDateTime) until = local_time(end);
    if (!from || g_date_time_compare(from, query->end) >= 0)
        return TRUE;

    gboolean all_day = i_cal_time_is_date(start);
    gboolean instant = !until || g_date_time_compare(until, from) <= 0;
    if (instant) {
        g_clear_pointer(&until, g_date_time_unref);
        until = all_day ? g_date_time_add_days(from, 1) : g_date_time_add_seconds(from, 1);
    }

    if (!until || g_date_time_compare(until, query->first) <= 0)
        return TRUE;

    const char *summary = i_cal_component_get_summary(component);
    const char *location = i_cal_component_get_location(component);
    g_autoptr(GDateTime) day = g_date_time_ref(query->first);
    if (g_date_time_compare(from, day) > 0) {
        int offset = g_date_time_get_day_of_month(from) - 1;
        g_clear_pointer(&day, g_date_time_unref);
        day = g_date_time_add_days(query->first, offset);
    }

    while (g_date_time_compare(day, until) < 0 && g_date_time_compare(day, query->end) < 0) {
        GDateTime *next = g_date_time_add_days(day, 1);
        int index = g_date_time_get_day_of_month(day) - 1;
        CalendarEvent *event = g_new0(CalendarEvent, 1);
        event->title = event_text(summary && *summary ? summary : "Untitled event");
        event->source = event_text(query->source);
        event->location = event_text(location);
        event->color = query->color;
        event->start = g_date_time_to_unix(from);
        event->all_day = all_day;

        if (all_day) {
            event->time = g_strdup("All day");
        } else if (instant) {
            event->time = g_date_time_format(from, "%H:%M");
        } else {
            g_autofree char *a = g_date_time_compare(from, day) < 0 ?
                                 g_strdup("00:00") : g_date_time_format(from, "%H:%M");
            g_autofree char *b = g_date_time_compare(until, next) >= 0 ?
                                 g_strdup("24:00") : g_date_time_format(until, "%H:%M");
            event->time = g_strdup_printf("%s – %s", a, b);
        }

        if (!query->month->days[index])
            query->month->days[index] = g_ptr_array_new_with_free_func(event_free);

        g_ptr_array_add(query->month->days[index], event);
        g_date_time_unref(day);
        day = next;
    }
    return TRUE;
}

static void
read_month(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    (void)source;
    GDateTime *first = data;
    g_autoptr(GDateTime) end = g_date_time_add_months(first, 1);
    CalendarMonth *month = g_new0(CalendarMonth, 1);
    EventQuery query = { .month = month, .first = first, .end = end };
    g_autoptr(GError) error = NULL;
    GSettingsSchemaSource *schemas = g_settings_schema_source_get_default();
    g_autoptr(GSettingsSchema) defaults = NULL;
    if (schemas)
        defaults = g_settings_schema_source_lookup(schemas, "org.gnome.Evolution.DefaultSources", TRUE);

    if (!defaults) {
        g_strlcpy(month->status, "Calendar service unavailable", sizeof month->status);
        g_task_return_pointer(task, month, month_free);
        return;
    }

    ESourceRegistry *registry = e_source_registry_new_sync(cancel, &error);
    if (!registry) {
        g_debug("Calendar service: %s", error->message);
        g_strlcpy(month->status, "Calendar service unavailable", sizeof month->status);
        g_task_return_pointer(task, month, month_free);
        return;
    }

    GList *sources = e_source_registry_list_enabled(registry, E_SOURCE_EXTENSION_CALENDAR);
    guint loaded = 0;
    guint failed = 0;
    const char *tzid = g_time_zone_get_identifier(g_date_time_get_timezone(first));
    ICalTimezone *zone = i_cal_timezone_get_builtin_timezone(tzid);
    for (GList *it = sources; it && !g_cancellable_is_cancelled(cancel); it = it->next) {
        ESource *calendar = it->data;
        ESourceSelectable *settings = e_source_get_extension(calendar, E_SOURCE_EXTENSION_CALENDAR);
        if (!e_source_selectable_get_selected(settings))
            continue;

        g_clear_error(&error);
        EClient *client = e_cal_client_connect_sync(calendar,
                                                    E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                                    5,
                                                    cancel,
                                                    &error);
        if (!client) {
            failed++;
            g_debug("Calendar connection: %s", error->message);
            continue;
        }

        if (zone)
            e_cal_client_set_default_timezone(E_CAL_CLIENT(client), zone);

        const char *color = e_source_selectable_get_color(settings);
        query.color = color && color[0] == '#' && strlen(color) == 7 ?
                      g_ascii_strtoull(color + 1, NULL, 16) : 0x65baf5;
        query.source = e_source_get_display_name(calendar);
        e_cal_client_generate_instances_sync(E_CAL_CLIENT(client),
                                             g_date_time_to_unix(first),
                                             g_date_time_to_unix(end),
                                             cancel,
                                             add_instance,
                                             &query);
        g_object_unref(client);
        loaded++;
    }

    g_list_free_full(sources, g_object_unref);
    g_object_unref(registry);

    if (!loaded || failed) {
        const char *status = !failed ? "No calendars selected" :
                             loaded ? "Some calendars unavailable" : "Calendars unavailable";
        g_strlcpy(month->status, status, sizeof month->status);
    }

    for (guint i = 0; i < G_N_ELEMENTS(month->days); i++) {
        if (month->days[i])
            g_ptr_array_sort(month->days[i], compare_events);
    }

    g_task_return_pointer(task, month, month_free);
}

static void
stop_read(Calendar *calendar)
{
    if (calendar->task) {
        g_cancellable_cancel(g_task_get_cancellable(calendar->task));
        g_clear_object(&calendar->task);
    }
}

Calendar *
calendar_new(void)
{
    return g_new0(Calendar, 1);
}

const CalendarMonth *
calendar_update(Calendar *calendar, const GDate *date)
{
    guint year = g_date_get_year(date);
    guint month = g_date_get_month(date);
    guint key = year * 12 + month;
    gint64 now = g_get_monotonic_time();
    if (calendar->key != key) {
        stop_read(calendar);
        g_clear_pointer(&calendar->month, month_free);
        calendar->key = key;
        calendar->refresh = 0;
    }

    if (calendar->task && g_task_get_completed(calendar->task)) {
        g_clear_pointer(&calendar->month, month_free);
        calendar->month = g_task_propagate_pointer(calendar->task, NULL);
        g_clear_object(&calendar->task);
        calendar->refresh = now + G_TIME_SPAN_MINUTE;
    }

    if (!calendar->task && now >= calendar->refresh) {
        g_autoptr(GCancellable) cancel = g_cancellable_new();
        GDateTime *first = g_date_time_new_local(year, month, 1, 0, 0, 0);
        if (!first)
            return NULL;

        calendar->task = g_task_new(NULL, cancel, NULL, NULL);
        g_task_set_task_data(calendar->task, first, (GDestroyNotify)g_date_time_unref);
        g_task_run_in_thread(calendar->task, read_month);
    }
    return calendar->month;
}

void
calendar_free(Calendar *calendar)
{
    stop_read(calendar);
    g_clear_pointer(&calendar->month, month_free);
    g_free(calendar);
}
