/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#define _POSIX_C_SOURCE 200809L

#include "daemon/audio.h"
#include "daemon/overdrive.h"
#include "daemon/session.h"
#include "daemon/usb.h"

struct session {
    Shell *shell;
    ShellTouches touches;
    HeadunitContext *context;
    GThread *worker;
    GCancellable *cancellable;
    UsbConnection *usb;
    GDBusConnection *power_bus;
    AudioCapture *audio;
    GMutex lock;
    session_options options;
    headunit_video_config config;
    gboolean video_ready;
    gboolean keyframe;
    gboolean finished;
    int result;
};

static void
on_state(void *userdata, headunit_state state)
{
    Session *session = userdata;
    switch (state) {
    case HEADUNIT_STATE_IDLE:
        shell_set_status(session->shell, "IDLE");
        break;
    case HEADUNIT_STATE_CONNECTING:
        shell_set_status(session->shell, "NEGOTIATING");
        break;
    case HEADUNIT_STATE_ACTIVE:
        if (!session->options.preview && !session->power_bus)
            session->power_bus = overdrive_enable(session->cancellable);
        shell_set_status(session->shell, "CONNECTED");
        break;
    case HEADUNIT_STATE_CLOSED:
    case HEADUNIT_STATE_FAILED:
        g_mutex_lock(&session->lock);
        session->video_ready = FALSE;
        g_mutex_unlock(&session->lock);
        shell_set_status(session->shell, state == HEADUNIT_STATE_CLOSED ? "DISCONNECTED" : "FAILED");
        break;
    }
}

static void
on_video_ready(void *userdata, const headunit_video_config *config)
{
    Session *session = userdata;
    g_mutex_lock(&session->lock);
    session->config = *config;
    session->video_ready = TRUE;
    session->keyframe = TRUE;
    g_mutex_unlock(&session->lock);
    shell_set_status(session->shell, "PROJECTING");
    g_message("head unit requested %ux%u at %u fps", config->width, config->height, config->fps);
}

static void
on_audio_ready(void *userdata, const headunit_audio_config *config)
{
    Session *session = userdata;
    if (!session->audio)
        session->audio = audio_capture_new(session->context, config);
}

static void
on_keyframe(void *userdata)
{
    Session *session = userdata;
    g_mutex_lock(&session->lock);
    session->keyframe = TRUE;
    g_mutex_unlock(&session->lock);
}

static void
on_touch(void *userdata, const headunit_touch_event *event)
{
    Session *session = userdata;
    g_mutex_lock(&session->lock);
    headunit_video_config config = session->config;
    gboolean ready = session->video_ready;
    g_mutex_unlock(&session->lock);

    if (!ready || !config.width || !config.height)
        return;

    int x = event->x * SHELL_WIDTH / config.width;
    int y = event->y * SHELL_HEIGHT / config.height;
    shell_finger(session->shell, &session->touches, event->action, event->pointer_id, x, y);
}

static void
on_key(void *userdata, const headunit_key_event *event)
{
    Session *session = userdata;
    shell_key(session->shell, event->keycode, event->down);
}

static int
connect_transport(Session *session)
{
    const session_options *options = &session->options;
    if (!options->host && !options->listen) {
        g_autoptr(GError) error = NULL;

        session->usb = usb_connection_prepare(session->context,
                                              options->timeout_ms, session->cancellable, &error);
        if (!session->usb) {
            if (g_cancellable_is_cancelled(session->cancellable))
                return HEADUNIT_OK;

            g_warning("Could not prepare USB accessory: %s", error->message);
            return HEADUNIT_ERR_IO;
        }

        return HEADUNIT_OK;
    }

    if (options->listen) {
        g_message("waiting for a head unit on %s:%d", options->listen_any ? "0.0.0.0" : "127.0.0.1", options->port);
        return headunit_listen_tcp(session->context, options->port, options->timeout_ms, options->listen_any);
    }

    g_message("connecting to %s:%d", options->host, options->port);
    return headunit_connect_tcp(session->context, options->host, options->port, options->timeout_ms);
}

static gpointer
run_session(gpointer userdata)
{
    Session *session = userdata;

    int rc = connect_transport(session);
    if (rc == HEADUNIT_OK && !g_cancellable_is_cancelled(session->cancellable))
        rc = headunit_run(session->context);
    if (rc != HEADUNIT_OK)
        g_warning("head unit session failed: %d", rc);

    audio_capture_free(g_steal_pointer(&session->audio));

    g_mutex_lock(&session->lock);
    session->video_ready = FALSE;
    session->result = rc;
    session->finished = TRUE;
    g_mutex_unlock(&session->lock);
    overdrive_disable(g_steal_pointer(&session->power_bus));
    shell_set_status(session->shell, rc == HEADUNIT_OK ? "DISCONNECTED" : "FAILED");
    return NULL;
}

Session *
session_new(Shell *shell, const session_options *options)
{
    Session *session = g_new0(Session, 1);
    g_mutex_init(&session->lock);
    session->cancellable = g_cancellable_new();
    session->shell = shell;
    session->options = *options;

    headunit_options config = {
        .role = HEADUNIT_ROLE_PHONE,
        .cert_path = options->cert,
        .key_path = options->key,
        .ca_path = options->ca,
        .insecure_accept_any_cert = options->insecure,
        .name = "Headunit Server",
        .enable_audio = !options->no_audio
    };

    headunit_callbacks callbacks = {
        .userdata = session,
        .state = on_state,
        .touch = on_touch,
        .key = on_key,
        .video_ready = on_video_ready,
        .keyframe = on_keyframe,
        .audio_ready = on_audio_ready
    };

    session->context = headunit_init(&config, &callbacks);
    if (!session->context) {
        session_free(session);
        return NULL;
    }

    shell_set_status(shell, "CONNECTING");
    session->worker = g_thread_new("headunit", run_session, session);
    return session;
}

void
session_free(Session *session)
{
    if (!session)
        return;

    if (session->worker) {
        g_cancellable_cancel(session->cancellable);
        headunit_stop(session->context);
        g_thread_join(session->worker);
    }
    headunit_cleanup(session->context);
    usb_connection_restore(session->usb);
    g_clear_object(&session->cancellable);
    g_mutex_clear(&session->lock);
    g_free(session);
}

gboolean
session_get_video(Session *session, headunit_video_config *config, gboolean *keyframe)
{
    g_mutex_lock(&session->lock);
    gboolean ready = session->video_ready;
    if (ready) {
        *config = session->config;
        *keyframe = session->keyframe;
        session->keyframe = FALSE;
    }
    g_mutex_unlock(&session->lock);
    return ready;
}

int
session_send_video(Session *session, const uint8_t *data, size_t len)
{
    return headunit_send_video(session->context, data, len);
}

gboolean
session_finished(Session *session, int *result)
{
    g_mutex_lock(&session->lock);
    gboolean finished = session->finished;
    if (finished && result)
        *result = session->result;
    g_mutex_unlock(&session->lock);
    return finished;
}
