/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef ANIMATION_H
#define ANIMATION_H

#include "applet/shell-private.h"

/**
 * Compose the current frame and advance active transitions.
 *
 * @param shell Shell instance
 * @param state Shell snapshot
 * @param surface Destination surface
 */
void
animation_render(Shell *shell, shell_state *state, cairo_surface_t *surface);

#endif
