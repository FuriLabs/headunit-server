/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef AUDIO_H
#define AUDIO_H

#include <headunit.h>

typedef struct audio_capture AudioCapture;

/**
 * Start capturing system playback for a negotiated phone audio channel.
 *
 * @param context Active head unit context
 * @param config Negotiated audio format
 * @return Capture instance, or NULL if the format is unsupported
 */
AudioCapture *
audio_capture_new(HeadunitContext *context, const headunit_audio_config *config);

/**
 * Stop capture, restore audio routing and join the worker.
 *
 * @param audio Capture instance or NULL
 */
void
audio_capture_free(AudioCapture *audio);

#endif
