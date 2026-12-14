/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "weather.h"

#include <geoclue.h>
#include <libgweather/gweather.h>

#define REFRESH_INTERVAL_SECONDS (15 * 60)
#define DESKTOP_ID "io.furios.HeadunitServer"
#define CONTACT_INFO "contact@furilabs.com"

struct weather {
    GClueSimple *geoclue;
    GCancellable *cancel;
    GWeatherLocation *city;
    GWeatherInfo *info;
    GSettings *settings;
    GSettings *locations;
    WeatherInfo display;
    guint timer;
    gboolean located;
};

static GSettings *
settings_for(const char *id, const char *key)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    if (!source)
        return NULL;

    g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, id, TRUE);
    if (!schema || !g_settings_schema_has_key(schema, key))
        return NULL;

    return g_settings_new_full(schema, NULL, NULL);
}

static void
label(char *out, gsize size, const char *value)
{
    const char *end;
    g_strlcpy(out, value ? value : "", size);
    if (!g_utf8_validate(out, -1, &end))
        out[end - out] = 0;
}

static GWeatherTemperatureUnit
temperature_unit(Weather *weather)
{
    g_autofree char *value = NULL;
    if (weather->settings)
        value = g_settings_get_string(weather->settings, "temperature-unit");

    if (!g_strcmp0(value, "kelvin"))
        return GWEATHER_TEMP_UNIT_KELVIN;
    if (!g_strcmp0(value, "centigrade"))
        return GWEATHER_TEMP_UNIT_CENTIGRADE;
    if (!g_strcmp0(value, "fahrenheit"))
        return GWEATHER_TEMP_UNIT_FAHRENHEIT;

    return gweather_temperature_unit_to_real(GWEATHER_TEMP_UNIT_DEFAULT);
}

static gboolean
temperature(GWeatherInfo *info, GWeatherTemperatureUnit unit, gboolean apparent,
            char *out, gsize size)
{
    double value;
    gboolean valid = apparent ? gweather_info_get_value_apparent(info, unit, &value) :
                                gweather_info_get_value_temp(info, unit, &value);
    if (!valid)
        return FALSE;

    const char *suffix = unit == GWEATHER_TEMP_UNIT_KELVIN ? "K" :
                         unit == GWEATHER_TEMP_UNIT_FAHRENHEIT ? "°F" : "°C";
    g_snprintf(out, size, "%.0f %s", value > -0.5 && value < 0.5 ? 0.0 : value, suffix);
    return TRUE;
}

static void
updated(GWeatherInfo *info, gpointer data)
{
    Weather *weather = data;
    WeatherInfo *view = &weather->display;
    if (!gweather_info_is_valid(info)) {
        label(view->status, sizeof view->status, *view->temperature ?
              "Update failed. Last known conditions" : "Weather unavailable");
        return;
    }

    GWeatherTemperatureUnit unit = temperature_unit(weather);
    if (!temperature(info, unit, FALSE, view->temperature, sizeof view->temperature)) {
        g_autofree char *temp = gweather_info_get_temp(info);
        label(view->temperature, sizeof view->temperature, temp);
    }

    if (!temperature(info, unit, TRUE, view->feels_like, sizeof view->feels_like))
        label(view->feels_like, sizeof view->feels_like, "-");

    g_autofree char *conditions = gweather_info_get_conditions(info);
    g_autofree char *sky = gweather_info_get_sky(info);
    g_autofree char *wind = gweather_info_get_wind(info);
    g_autofree char *humidity = gweather_info_get_humidity(info);
    label(view->conditions, sizeof view->conditions,
          conditions && *conditions && strcmp(conditions, "-") ? conditions : sky);
    label(view->wind, sizeof view->wind, wind);
    label(view->humidity, sizeof view->humidity, humidity);
    label(view->icon, sizeof view->icon, gweather_info_get_symbolic_icon_name(info));
    view->status[0] = 0;

    time_t stamp;
    view->updated[0] = 0;
    if (gweather_info_get_value_update(info, &stamp)) {
        g_autoptr(GDateTime) when = g_date_time_new_from_unix_local(stamp);
        if (when) {
            g_autofree char *time = g_date_time_format(when, "%a %H:%M");
            label(view->updated, sizeof view->updated, time);
        }
    }

    view->count = 0;
    time_t next = g_get_real_time() / G_TIME_SPAN_SECOND;
    for (GSList *it = gweather_info_get_forecast_list(info);
         it && view->count < WEATHER_FORECAST_COUNT; it = it->next) {
        GWeatherInfo *forecast = it->data;
        if (!gweather_info_get_value_update(forecast, &stamp) || stamp <= next)
            continue;

        WeatherForecast *slot = &view->forecast[view->count];
        g_autoptr(GDateTime) when = g_date_time_new_from_unix_local(stamp);
        if (!when || !temperature(forecast, unit, FALSE, slot->temperature, sizeof slot->temperature))
            continue;

        g_autofree char *time = g_date_time_format(when, "%H:%M");
        label(slot->time, sizeof slot->time, time);
        label(slot->icon, sizeof slot->icon, gweather_info_get_symbolic_icon_name(forecast));
        next = stamp;
        view->count++;
    }
}

static void
unit_changed(GSettings *settings, const char *key, gpointer data)
{
    Weather *weather = data;
    (void)settings;
    (void)key;

    if (weather->info && gweather_info_is_valid(weather->info))
        updated(weather->info, weather);
}

static void
clear_location(Weather *weather)
{
    if (weather->info) {
        g_signal_handlers_disconnect_by_data(weather->info, weather);
        gweather_info_abort(weather->info);
        g_clear_object(&weather->info);
    }

    g_clear_object(&weather->city);
    weather->display = (WeatherInfo){ 0 };
}

static void
set_location(Weather *weather, GWeatherLocation *city)
{
    if (weather->city && gweather_location_equal(weather->city, city)) {
        weather->display.saved = !weather->located;
        return;
    }

    clear_location(weather);
    weather->city = g_object_ref(city);
    WeatherInfo *view = &weather->display;
    view->saved = !weather->located;
    label(view->city, sizeof view->city, gweather_location_get_name(city));
    label(view->status, sizeof view->status, "Loading weather...");
    weather->info = gweather_info_new(city);
    gweather_info_set_application_id(weather->info, DESKTOP_ID);
    gweather_info_set_contact_info(weather->info, CONTACT_INFO);
    gweather_info_set_enabled_providers(weather->info,
                                        GWEATHER_PROVIDER_METAR | GWEATHER_PROVIDER_MET_NO);
    g_signal_connect(weather->info, "updated", G_CALLBACK(updated), weather);
    gweather_info_update(weather->info);
}

static void
saved_changed(GSettings *settings, const char *key, gpointer data)
{
    Weather *weather = data;
    (void)key;
    if (weather->located)
        return;

    g_autoptr(GVariant) locations = g_settings_get_value(settings, "locations");
    if (g_variant_is_of_type(locations, G_VARIANT_TYPE("av")) && g_variant_n_children(locations)) {
        g_autoptr(GVariant) first = g_variant_get_child_value(locations, 0);
        g_autoptr(GVariant) value = g_variant_get_variant(first);
        g_autoptr(GWeatherLocation) world = gweather_location_get_world();
        g_autoptr(GWeatherLocation) city = world ? gweather_location_deserialize(world, value) : NULL;
        if (city) {
            set_location(weather, city);
            return;
        }
    }

    clear_location(weather);
}

static void
location_changed(GClueSimple *simple, GParamSpec *pspec, gpointer data)
{
    Weather *weather = data;
    GClueLocation *location = gclue_simple_get_location(simple);
    (void)pspec;

    if (!location)
        return;

    g_autoptr(GWeatherLocation) world = gweather_location_get_world();
    if (!world)
        return;

    g_autoptr(GWeatherLocation) city = gweather_location_find_nearest_city(world,
                                                                           gclue_location_get_latitude(location),
                                                                           gclue_location_get_longitude(location));
    if (city) {
        weather->located = TRUE;
        set_location(weather, city);
    }
}

static void
geoclue_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    Weather *weather = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GClueSimple) simple = gclue_simple_new_finish(result, &error);
    (void)source;

    if (weather->cancel && simple) {
        weather->geoclue = g_steal_pointer(&simple);
        g_signal_connect(weather->geoclue, "notify::location", G_CALLBACK(location_changed), weather);
        location_changed(weather->geoclue, NULL, weather);
    } else if (weather->cancel && error) {
        g_debug("GeoClue unavailable: %s", error->message);
    }

    g_atomic_rc_box_release(weather);
}

static gboolean
refresh(gpointer data)
{
    Weather *weather = data;
    if (weather->info)
        gweather_info_update(weather->info);
    return G_SOURCE_CONTINUE;
}

Weather *
weather_new(void)
{
    Weather *weather = g_atomic_rc_box_new0(Weather);
    weather->settings = settings_for("org.gnome.GWeather4", "temperature-unit");
    if (weather->settings)
        g_signal_connect(weather->settings, "changed::temperature-unit", G_CALLBACK(unit_changed), weather);

    weather->locations = settings_for("org.gnome.Weather", "locations");
    if (weather->locations) {
        g_signal_connect(weather->locations, "changed::locations", G_CALLBACK(saved_changed), weather);
        saved_changed(weather->locations, NULL, weather);
    }

    weather->cancel = g_cancellable_new();
    gclue_simple_new(DESKTOP_ID,
                     GCLUE_ACCURACY_LEVEL_CITY,
                     weather->cancel,
                     geoclue_ready,
                     g_atomic_rc_box_acquire(weather));
    weather->timer = g_timeout_add_seconds(REFRESH_INTERVAL_SECONDS, refresh, weather);
    return weather;
}

const WeatherInfo *
weather_get_info(Weather *weather)
{
    return &weather->display;
}

void
weather_free(Weather *weather)
{
    g_clear_handle_id(&weather->timer, g_source_remove);
    g_cancellable_cancel(weather->cancel);
    g_clear_object(&weather->cancel);

    if (weather->geoclue)
        g_signal_handlers_disconnect_by_data(weather->geoclue, weather);

    g_clear_object(&weather->geoclue);
    g_clear_object(&weather->settings);
    g_clear_object(&weather->locations);
    clear_location(weather);
    g_atomic_rc_box_release(weather);
}
