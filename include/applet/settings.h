/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef SETTINGS_H
#define SETTINGS_H

#include "applet/shell-private.h"

#include <gio/gio.h>

/**
 * Open the application settings, including the local preview schema.
 *
 * @param key Optional required key, or NULL
 * @return New settings object, or NULL if the schema or key is unavailable
 */
GSettings *
headunit_settings(const char *key);

/**
 * Load saved headunit preferences and watch the desktop appearance.
 *
 * @param state Shell state
 */
void
settings_init(shell_state *state);

/**
 * Refresh the effective theme and collect completed wallpaper loads.
 *
 * @param state Shell state
 */
void
settings_update(shell_state *state);

/**
 * Release desktop settings and cached wallpaper resources.
 *
 * @param state Shell state
 */
void
settings_free(shell_state *state);

/**
 * Look up settings controls for the active section.
 *
 * @param page Settings page
 * @param[out] buttons Controls for this section
 * @return Number of controls
 */
int
settings_buttons(shell_page page, const shell_button **buttons);

/**
 * Apply the selected settings control.
 *
 * @param state Shell state
 * @param index Button index within the section
 */
void
settings_activate(shell_state *state, int index);

/**
 * Draw the settings panels and section content.
 *
 * @param cr Cairo context
 * @param state Shell snapshot
 */
void
draw_settings(cairo_t *cr, const shell_state *state);

/**
 * Draw a settings control.
 *
 * @param cr Cairo context
 * @param state Shell snapshot
 * @param index Shell button index
 */
void
draw_setting(cairo_t *cr, const shell_state *state, int index);

#endif
