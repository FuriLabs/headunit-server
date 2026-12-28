/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef ENCODER_H
#define ENCODER_H

#include <cairo.h>
#include <glib.h>
#include <stdint.h>

typedef struct encoder Encoder;

/**
 * Create an Annex B H.264 encoder for the negotiated video format.
 *
 * @param width Frame width in pixels
 * @param height Frame height in pixels
 * @param fps Frame rate
 * @param bitrate_kbps Target bitrate in kilobits per second
 * @return Encoder instance, or NULL on failure
 */
Encoder *
encoder_new(int width, int height, int fps, int bitrate_kbps);

/**
 * Destroy the encoder and its frame buffers.
 *
 * @param encoder Encoder instance, or NULL
 */
void
encoder_free(Encoder *encoder);

/**
 * Encode one RGB24 surface as a complete H.264 access unit.
 *
 * @param encoder Encoder instance
 * @param surface RGB24 image surface matching the encoder dimensions
 * @param damage Changed pixel rectangles, or NULL for a full conversion
 * @param keyframe Request an IDR frame
 * @param data Output pointer to borrowed encoded data
 * @param len Output length in bytes
 * @return TRUE on success, FALSE on failure
 */
gboolean
encoder_encode(Encoder *encoder,
               cairo_surface_t *surface,
               const cairo_region_t *damage,
               gboolean keyframe,
               const uint8_t **data,
               size_t *len);

#endif
