/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef MUSIC_H
#define MUSIC_H

#include <glib.h>
#include <cairo.h>

typedef struct music Music;

typedef struct {
    cairo_surface_t *art;
    unsigned art_colors[2];
    gboolean playing;
    gboolean has_progress;
    double progress;
    char title[512];
    char artist[512];
    char status[256];
} MusicInfo;

/**
 * Start player discovery on the render thread.
 *
 * @return Music instance to release with music_free()
 */
Music *
music_new(void);

/**
 * Stop discovery and release the music instance.
 *
 * @param music Music instance
 */
void
music_free(Music *music);

/**
 * Select a player and copy its cached metadata.
 *
 * @param music Music instance
 * @param[out] info Caller-owned snapshot populated even without a player
 */
void
music_snapshot(Music *music, MusicInfo *info);

/**
 * Send a playback command asynchronously.
 *
 * @param music Music instance
 * @param method MPRIS method name such as PlayPause, Play, Pause,
 *               Previous or Next
 */
void
music_command(Music *music, const char *method);

#endif
