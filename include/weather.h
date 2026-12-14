/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef WEATHER_H
#define WEATHER_H

#include <glib.h>

#define WEATHER_FORECAST_COUNT 4

typedef struct weather Weather;

typedef struct {
    char time[16];
    char temperature[32];
    char icon[80];
} WeatherForecast;

typedef struct {
    char city[160];
    char temperature[32];
    char icon[80];
    char conditions[128];
    char feels_like[32];
    char wind[128];
    char humidity[64];
    char updated[64];
    char status[160];
    gboolean saved;
    guint count;
    WeatherForecast forecast[WEATHER_FORECAST_COUNT];
} WeatherInfo;

/**
 * Start location discovery and periodic weather updates.
 *
 * @return Weather instance
 */
Weather *
weather_new(void);

/**
 * Read the cached conditions.
 *
 * @param weather Weather instance
 * @return Borrowed display data
 */
const WeatherInfo *
weather_get_info(Weather *weather);

/**
 * Stop location tracking and release the weather data.
 *
 * @param weather Weather instance
 */
void
weather_free(Weather *weather);

#endif
