/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef SESSION_H
#define SESSION_H

#include <glib.h>
#include "applet/shell.h"

typedef struct session Session;

typedef struct {
    const char *host;
    int listen;
    int listen_any;
    int port;
    int timeout_ms;
    const char *cert;
    const char *key;
    const char *ca;
    int insecure;
    gboolean preview;
    gboolean no_audio;
} session_options;

/**
 * Create a phone-role session and start its protocol worker.
 *
 * @param shell Shell receiving connection status and input events
 * @param options Session options
 * @return Session instance, or NULL on failure
 */
Session *
session_new(Shell *shell, const session_options *options);

/**
 * Stop the protocol worker, join it, release the context and restore USB mode.
 *
 * @param session Session instance, or NULL
 */
void
session_free(Session *session);

/**
 * Read the negotiated video configuration and consume a keyframe request.
 *
 * @param session Session instance
 * @param config Output video configuration
 * @param keyframe Output keyframe request
 * @return TRUE when video is ready, FALSE otherwise
 */
gboolean
session_get_video(Session *session, headunit_video_config *config, gboolean *keyframe);

/**
 * Submit one complete Annex B access unit.
 *
 * @param session Session instance
 * @param data Encoded access unit
 * @param len Access unit length in bytes
 * @return HEADUNIT_OK or a negative error code
 */
int
session_send_video(Session *session, const uint8_t *data, size_t len);

/**
 * Check whether the protocol worker has exited.
 *
 * @param session Session instance
 * @param result Optional output status when the worker has exited
 * @return TRUE if the worker has exited, FALSE otherwise
 */
gboolean
session_finished(Session *session, int *result);

#endif
