/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef SHELL_H
#define SHELL_H

#include <cairo.h>
#include <headunit.h>

#define SHELL_WIDTH 1280
#define SHELL_HEIGHT 720

typedef struct shell Shell;

/**
 * Allocate the shared shell state.
 *
 * @return Shell instance
 */
Shell *
shell_new(void);

/**
 * Free the shell after all input producers have stopped.
 *
 * @param shell Shell instance, or NULL
 */
void
shell_free(Shell *shell);

/**
 * Release active sensors while projection is disconnected.
 *
 * @param shell Shell instance
 */
void
shell_suspend(Shell *shell);

/**
 * Render the shell into an RGB24 image surface of any supported size.
 *
 * @param shell Shell instance
 * @param surface Destination RGB24 surface retained unchanged between frames
 * @return Borrowed pixel damage valid until the next render or shell destruction
 */
const cairo_region_t *
shell_render(Shell *shell, cairo_surface_t *surface);

/**
 * Set the connection status shown by the shell.
 *
 * @param shell Shell instance
 * @param status Status text
 */
void
shell_set_status(Shell *shell, const char *status);

/**
 * Handle input in SHELL_WIDTH by SHELL_HEIGHT coordinates.
 *
 * @param shell Shell instance
 * @param action Touch action
 * @param x Horizontal logical coordinate
 * @param y Vertical logical coordinate
 */
void
shell_touch(Shell *shell, headunit_touch_action action, int x, int y);

/**
 * Scroll the contact list by a number of rows.
 *
 * @param shell Shell instance
 * @param rows Positive to scroll down, negative to scroll up
 */
void
shell_scroll(Shell *shell, int rows);

/**
 * Handle an Android keycode.
 *
 * @param shell Shell instance
 * @param keycode Android keycode
 * @param down Nonzero for key press, zero for key release
 */
void
shell_key(Shell *shell, uint32_t keycode, int down);

#endif
