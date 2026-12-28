/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#define _POSIX_C_SOURCE 200809L

#include "daemon/encoder.h"
#include "daemon/overdrive.h"
#include "daemon/preview.h"
#include "daemon/session.h"
#include "applet/shell.h"

static volatile sig_atomic_t stopping;

static void
on_signal(int signum)
{
    (void)signum;
    stopping = 1;
}

static gboolean
is_supported_video(const headunit_video_config *config)
{
    if (config->codec != HEADUNIT_VIDEO_H264)
        return FALSE;
    if (config->fps != 30 && config->fps != 60)
        return FALSE;

    return (config->width == 800 && config->height == 480) ||
           (config->width == 1280 && config->height == 720) ||
           (config->width == 1920 && config->height == 1080);
}

static gboolean
same_video(const headunit_video_config *a, const headunit_video_config *b)
{
    return a->codec == b->codec && a->width == b->width &&
           a->height == b->height && a->fps == b->fps;
}

static int
run(Shell *shell,
    Preview *preview,
    const session_options *options,
    int bitrate,
    headunit_video_config default_config)
{
    Session *session = NULL;
    gboolean usb = options && !options->host && !options->listen;
    gboolean reconnect = FALSE;
    gint64 retry_at = 0;
    headunit_video_config current = { 0 };
    cairo_surface_t *surface = NULL;
    Encoder *encoder = NULL;
    gboolean force_idr = TRUE;
    int result = EXIT_SUCCESS;

    while (!stopping) {
        gint64 start = g_get_monotonic_time();
        for (int i = 0; i < 16 && g_main_context_iteration(NULL, FALSE); i++)
            continue;

        int rc;
        if (session && (session_finished(session, &rc) || reconnect)) {
            if (!usb) {
                result = rc == HEADUNIT_OK ? EXIT_SUCCESS : EXIT_FAILURE;
                break;
            }

            shell_suspend(shell);
            session_free(session);
            session = NULL;
            encoder_free(encoder);
            encoder = NULL;
            reconnect = FALSE;
            retry_at = g_get_monotonic_time() + G_TIME_SPAN_SECOND;
            shell_set_status(shell, "WAITING FOR USB");
        }

        if (options && !session) {
            if (start < retry_at) {
                g_usleep(50000);
                continue;
            }

            session = session_new(shell, options);
            if (!session) {
                g_warning("could not create head unit session");
                result = EXIT_FAILURE;
                break;
            }
        }

        if (preview && !preview_poll(preview, shell))
            break;

        headunit_video_config config = default_config;
        gboolean keyframe = FALSE;
        gboolean ready = session && session_get_video(session, &config, &keyframe);
        if (!ready && !preview) {
            g_usleep(10000);
            continue;
        }

        if (!is_supported_video(&config)) {
            g_warning("unsupported video format: %ux%u at %u fps", config.width, config.height, config.fps);
            result = EXIT_FAILURE;
            break;
        }

        if (!surface || !same_video(&config, &current)) {
            if (surface)
                cairo_surface_destroy(surface);

            surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, config.width, config.height);
            if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
                g_warning("could not allocate framebuffer: %s", cairo_status_to_string(cairo_surface_status(surface)));
                result = EXIT_FAILURE;
                break;
            }

            encoder_free(encoder);
            encoder = NULL;
            current = config;
        }

        if (ready && !encoder) {
            encoder = encoder_new(config.width, config.height, config.fps, bitrate);
            if (!encoder) {
                result = EXIT_FAILURE;
                break;
            }

            force_idr = TRUE;
        }

        const cairo_region_t *damage = shell_render(shell, surface);
        if (preview && !preview_draw(preview, surface, damage)) {
            result = EXIT_FAILURE;
            break;
        }

        if (!ready)
            force_idr = TRUE;

        if (ready) {
            const uint8_t *data;
            size_t len;
            force_idr = force_idr || keyframe;
            if (!encoder_encode(encoder, surface, damage, force_idr, &data, &len)) {
                g_warning("could not encode video frame");
                result = EXIT_FAILURE;
                break;
            }

            if (len) {
                rc = session_send_video(session, data, len);
                if (rc == HEADUNIT_OK) {
                    force_idr = FALSE;
                } else if (rc == HEADUNIT_ERR_AGAIN || rc == HEADUNIT_ERR_STATE) {
                    /* A dropped P-frame breaks the reference chain so we have to recover with IDR. */
                    force_idr = TRUE;
                    g_debug("video frame not queued: %d", rc);
                } else {
                    g_warning("could not submit video frame: %d", rc);
                    if (usb) {
                        reconnect = TRUE;
                        continue;
                    }

                    result = EXIT_FAILURE;
                    break;
                }
            }
        }

        gint64 remaining = 1000000 / config.fps - (g_get_monotonic_time() - start);
        if (remaining > 0)
            g_usleep((gulong)remaining);
    }

    session_free(session);
    encoder_free(encoder);
    if (surface)
        cairo_surface_destroy(surface);

    return result;
}

int
main(int argc, char **argv)
{
    gchar *host = NULL;
    gchar *cert = NULL;
    gchar *key = NULL;
    gchar *ca = NULL;
    gboolean listen = FALSE;
    gboolean listen_any = FALSE;
    gboolean preview_enabled = FALSE;
    gchar *resolution = NULL;
    gboolean insecure = FALSE;
    gboolean no_audio = FALSE;
    gint port = 5277;
    gint timeout_ms = 30000;
    gint bitrate = 2000;
    GError *error = NULL;
    Shell *shell = NULL;
    Preview *preview = NULL;
    GDBusConnection *power_bus = NULL;
    int result = EXIT_FAILURE;

    GOptionEntry entries[] = {
        { "preview", 0, 0, G_OPTION_ARG_NONE, &preview_enabled, "Show a local Wayland window", NULL },
        { "resolution", 0, 0, G_OPTION_ARG_STRING, &resolution, "Preview resolution: 480p, 720p (default) or 1080p", "MODE" },
        { "tcp-connect", 0, 0, G_OPTION_ARG_STRING, &host, "Connect to a TCP head unit", "HOST" },
        { "tcp-listen", 0, 0, G_OPTION_ARG_NONE, &listen, "Listen for a TCP head unit", NULL },
        { "listen-any", 0, 0, G_OPTION_ARG_NONE, &listen_any, "Listen on all interfaces instead of loopback", NULL },
        { "port", 0, 0, G_OPTION_ARG_INT, &port, "TCP port (default 5277)", "PORT" },
        { "timeout", 0, 0, G_OPTION_ARG_INT, &timeout_ms, "Connection/device-open timeout in milliseconds (default 30000)", "MS" },
        { "cert", 0, 0, G_OPTION_ARG_FILENAME, &cert, "Phone TLS certificate", "PEM" },
        { "key", 0, 0, G_OPTION_ARG_FILENAME, &key, "Phone TLS private key", "PEM" },
        { "ca", 0, 0, G_OPTION_ARG_FILENAME, &ca, "Trusted CA certificate (otherwise system trust)", "PEM" },
        { "insecure", 0, 0, G_OPTION_ARG_NONE, &insecure, "Accept any peer certificate", NULL },
        { "no-audio", 0, 0, G_OPTION_ARG_NONE, &no_audio, "Disable car audio output", NULL },
        { "bitrate", 0, 0, G_OPTION_ARG_INT, &bitrate, "Video bitrate in kbit/s (default 2000)", "KBPS" },
        { 0 }
    };

    GOptionContext *options = g_option_context_new("- Android Auto projection shell");
    g_option_context_add_main_entries(options, entries, NULL);
    if (!g_option_context_parse(options, &argc, &argv, &error)) {
        g_warning("%s", error->message);
        g_error_free(error);
        goto out;
    }

    if ((host && listen) || argc != 1 || (listen_any && !listen)) {
        g_message("select either --tcp-connect or --tcp-listen; USB is the default");
        goto out;
    }

    if (port < 1 || port > 65535 || timeout_ms < 1 || bitrate < 100 || bitrate > 20000) {
        g_message("invalid port, timeout or video bitrate");
        goto out;
    }

    if (resolution && !preview_enabled) {
        g_message("--resolution requires --preview");
        goto out;
    }

    headunit_video_config default_config = {
        .codec = HEADUNIT_VIDEO_H264,
        .width = SHELL_WIDTH,
        .height = SHELL_HEIGHT,
        .fps = 30
    };

    if (g_strcmp0(resolution, "480p") == 0) {
        default_config.width = 800;
        default_config.height = 480;
    } else if (g_strcmp0(resolution, "1080p") == 0) {
        default_config.width = 1920;
        default_config.height = 1080;
    } else if (resolution && !g_str_equal(resolution, "720p")) {
        g_message("invalid resolution, use 480p, 720p or 1080p");
        goto out;
    }

    gboolean projection = !preview_enabled || host || listen;

    if (projection && (!cert || !key)) {
        g_message("projection requires --cert and --key");
        goto out;
    }

    if (insecure && projection)
        g_message("peer certificate verification disabled");

    struct sigaction action = {
        .sa_handler = on_signal
    };

    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    shell = shell_new();
    if (preview_enabled) {
        preview = preview_new(default_config.width, default_config.height);
        if (!preview)
            goto out;

        power_bus = overdrive_enable(NULL);
    }

    session_options config = {
        .host = host,
        .listen = listen,
        .listen_any = listen_any,
        .port = port,
        .timeout_ms = timeout_ms,
        .cert = cert,
        .key = key,
        .ca = ca,
        .insecure = insecure,
        .preview = preview_enabled,
        .no_audio = no_audio
    };

    result = run(shell, preview, projection ? &config : NULL, bitrate, default_config);

out:
    overdrive_disable(power_bus);
    preview_free(preview);
    shell_free(shell);
    g_option_context_free(options);
    g_free(resolution);
    g_free(host);
    g_free(cert);
    g_free(key);
    g_free(ca);
    return result;
}
