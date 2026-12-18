/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "music.h"

#include <gio/gio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <curl/curl.h>
#include <string.h>

#define PREFIX "org.mpris.MediaPlayer2."
#define PATH "/org/mpris/MediaPlayer2"
#define PLAYER "org.mpris.MediaPlayer2.Player"

#define ART_LIMIT (8 * 1024 * 1024)

struct music {
    GDBusConnection *bus;
    GHashTable *players;
    guint subscription;
    GMutex lock;
    char *selected;
    char *art_url;
    GTask *art_task;
    cairo_surface_t *art;
};

typedef struct {
    GDBusProxy *proxy;
    GVariant *track;
    gint64 next_read;
    gint64 position;
    gboolean playing;
    gboolean pending;
    gboolean discard;
} Player;

static size_t
art_write(char *data, size_t size, size_t count, void *userdata)
{
    GByteArray *bytes = userdata;
    if (!size || count > (ART_LIMIT - bytes->len) / size)
        return 0;
    g_byte_array_append(bytes, (const guint8 *)data, size * count);
    return size * count;
}

static int
art_progress(void *data, curl_off_t total, curl_off_t done,
             curl_off_t upload, curl_off_t sent)
{
    (void)total;
    (void)done;
    (void)upload;
    (void)sent;
    return g_cancellable_is_cancelled(data);
}

static cairo_surface_t *
art_decode(GByteArray *bytes, GCancellable *cancel)
{
    if (!bytes->len)
        return NULL;

    g_autoptr(GInputStream) input = g_memory_input_stream_new_from_data(bytes->data, bytes->len, NULL);
    g_autoptr(GdkPixbuf) pix = gdk_pixbuf_new_from_stream_at_scale(input, 400, 400,
                                                                   TRUE, cancel, NULL);
    if (!pix)
        return NULL;

    int w = gdk_pixbuf_get_width(pix);
    int h = gdk_pixbuf_get_height(pix);
    int channels = gdk_pixbuf_get_n_channels(pix);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return NULL;
    }

    guint8 *dest = cairo_image_surface_get_data(surface);
    const guint8 *src = gdk_pixbuf_read_pixels(pix);
    for (int y = 0; y < h; y++) {
        const guint8 *p = src + y * gdk_pixbuf_get_rowstride(pix);
        guint32 *row = (guint32 *)(dest + y * cairo_image_surface_get_stride(surface));
        for (int x = 0; x < w; x++, p += channels) {
            guint32 a = channels == 4 ? p[3] : 255;
            row[x] = (a << 24) | ((p[0] * a / 255) << 16) |
                     ((p[1] * a / 255) << 8) | (p[2] * a / 255);
        }
    }

    cairo_surface_mark_dirty(surface);
    return surface;
}

static void
art_load(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    (void)source;

    const char *url = data;
    g_autoptr(GByteArray) bytes = g_byte_array_new();
    cairo_surface_t *surface = NULL;

    if (g_str_has_prefix(url, "file://") || g_path_is_absolute(url)) {
        g_autofree char *path = g_path_is_absolute(url) ? g_strdup(url) :
                                g_filename_from_uri(url, NULL, NULL);
        if (path && g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
            g_autoptr(GFile) file = g_file_new_for_path(path);
            g_autoptr(GFileInputStream) stream = g_file_read(file, cancel, NULL);
            if (stream) {
                guint8 buf[16384];
                gssize n;

                while ((n = g_input_stream_read(G_INPUT_STREAM(stream), buf, sizeof buf,
                                                cancel, NULL)) > 0) {
                    if (bytes->len + n > ART_LIMIT)
                        break;
                    g_byte_array_append(bytes, buf, n);
                }

                if (n == 0)
                    surface = art_decode(bytes, cancel);
            }
        }
    } else if (g_str_has_prefix(url, "https://") || g_str_has_prefix(url, "http://")) {
        CURL *curl = curl_easy_init();
        if (curl) {
            curl_easy_setopt(curl, CURLOPT_URL, url);
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
            curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, art_write);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, bytes);
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, art_progress);
            curl_easy_setopt(curl, CURLOPT_XFERINFODATA, cancel);
            if (curl_easy_perform(curl) == CURLE_OK)
                surface = art_decode(bytes, cancel);
            curl_easy_cleanup(curl);
        }
    }

    g_task_return_pointer(task, surface, (GDestroyNotify)cairo_surface_destroy);
}

static cairo_surface_t *
art_update(Music *music, const char *url)
{
    if (g_strcmp0(music->art_url, url)) {
        if (music->art_task) {
            g_cancellable_cancel(g_task_get_cancellable(music->art_task));
            g_clear_object(&music->art_task);
        }

        g_clear_pointer(&music->art, cairo_surface_destroy);
        g_free(music->art_url);
        music->art_url = g_strdup(url);

        if (url && *url) {
            g_autoptr(GCancellable) cancel = g_cancellable_new();
            music->art_task = g_task_new(NULL, cancel, NULL, NULL);
            g_task_set_task_data(music->art_task, g_strdup(url), g_free);
            g_task_run_in_thread(music->art_task, art_load);
        }
    }

    if (music->art_task && g_task_get_completed(music->art_task)) {
        music->art = g_task_propagate_pointer(music->art_task, NULL);
        g_clear_object(&music->art_task);
    }

    return music->art;
}

static void
player_clear(gpointer data)
{
    Player *player = data;
    g_clear_pointer(&player->track, g_variant_unref);
    g_clear_object(&player->proxy);
}

static void
player_unref(gpointer data)
{
    g_rc_box_release_full(data, player_clear);
}

static void
position_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    Player *player = data;
    g_autoptr(GVariant) reply = g_dbus_proxy_call_finish(G_DBUS_PROXY(source), result, NULL);
    if (!player->discard) {
        player->position = -1;
        if (reply && g_variant_is_of_type(reply, G_VARIANT_TYPE("(v)"))) {
            g_autoptr(GVariant) value = NULL;
            g_variant_get(reply, "(v)", &value);
            if (g_variant_is_of_type(value, G_VARIANT_TYPE_INT64))
                player->position = g_variant_get_int64(value);
        }
    }

    player->pending = FALSE;
    player->discard = FALSE;
    player_unref(player);
}

static void
read_progress(Player *player, GVariant *meta, MusicInfo *info)
{
    gint64 length = 0;
    if (!meta || !g_variant_is_of_type(meta, G_VARIANT_TYPE_VARDICT) ||
        !g_variant_lookup(meta, "mpris:length", "x", &length) || length <= 0) {
        g_clear_pointer(&player->track, g_variant_unref);
        return;
    }

    if (!player->track || !g_variant_equal(player->track, meta)) {
        g_clear_pointer(&player->track, g_variant_unref);
        player->track = g_variant_ref(meta);
        player->position = -1;
        player->discard = player->pending;
        player->next_read = 0;
    }

    if (player->playing != info->playing) {
        player->playing = info->playing;
        player->next_read = 0;
    }

    gint64 now = g_get_monotonic_time();
    if (!player->pending && now >= player->next_read) {
        player->pending = TRUE;
        player->next_read = now + (info->playing ? 1 : 5) * G_TIME_SPAN_SECOND;
        g_dbus_proxy_call(player->proxy,
                          "org.freedesktop.DBus.Properties.Get",
                          g_variant_new("(ss)", PLAYER, "Position"),
                          G_DBUS_CALL_FLAGS_NO_AUTO_START,
                          1500,
                          NULL,
                          position_ready,
                          g_rc_box_acquire(player));
    }

    if (player->position >= 0) {
        info->has_progress = TRUE;
        info->progress = MIN(1.0, (double)player->position / length);
    }
}

static void
player_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;

    Player *player = data;
    g_autoptr(GError) error = NULL;

    player->proxy = g_dbus_proxy_new_finish(result, &error);
    if (!player->proxy)
        g_debug("MPRIS: %s", error->message);

    player_unref(player);
}

static void
add_player(Music *music, const char *name)
{
    if (!g_str_has_prefix(name, PREFIX) || g_hash_table_contains(music->players, name))
        return;

    Player *player = g_rc_box_new0(Player);
    g_hash_table_insert(music->players, g_strdup(name), player);
    g_dbus_proxy_new(music->bus, G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START,
                     NULL, name, PATH, PLAYER, NULL, player_ready, g_rc_box_acquire(player));
}

static void
owner_changed(GDBusConnection *bus, const char *sender, const char *path,
              const char *interface, const char *signal, GVariant *args, gpointer data)
{
    (void)bus;
    (void)sender;
    (void)path;
    (void)interface;
    (void)signal;

    Music *music = data;
    const char *name, *old, *owner;

    g_variant_get(args, "(&s&s&s)", &name, &old, &owner);
    if (*old)
        g_hash_table_remove(music->players, name);
    if (*owner)
        add_player(music, name);
}

Music *
music_new(void)
{
    Music *music = g_new0(Music, 1);
    g_autoptr(GError) error = NULL;
    g_mutex_init(&music->lock);
    music->players = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, player_unref);

    music->bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &error);
    if (!music->bus) {
        g_debug("MPRIS: %s", error->message);
        return music;
    }

    g_dbus_connection_set_exit_on_close(music->bus, FALSE);
    music->subscription = g_dbus_connection_signal_subscribe(music->bus,
                                                             "org.freedesktop.DBus",
                                                             "org.freedesktop.DBus",
                                                             "NameOwnerChanged",
                                                             "/org/freedesktop/DBus",
                                                             "org.mpris.MediaPlayer2",
                                                             G_DBUS_SIGNAL_FLAGS_MATCH_ARG0_NAMESPACE,
                                                             owner_changed,
                                                             music,
                                                             NULL);

    g_autoptr(GVariant) names = g_dbus_connection_call_sync(music->bus,
                                                            "org.freedesktop.DBus",
                                                            "/org/freedesktop/DBus",
                                                            "org.freedesktop.DBus",
                                                            "ListNames",
                                                            NULL,
                                                            G_VARIANT_TYPE("(as)"),
                                                            G_DBUS_CALL_FLAGS_NONE,
                                                            1500,
                                                            NULL,
                                                            &error);
    if (names) {
        g_autoptr(GVariantIter) iter = NULL;
        const char *name;
        g_variant_get(names, "(as)", &iter);
        while (g_variant_iter_next(iter, "&s", &name))
            add_player(music, name);
    } else {
        g_debug("MPRIS: %s", error->message);
    }

    return music;
}

void
music_free(Music *music)
{
    art_update(music, NULL);
    if (music->subscription)
        g_dbus_connection_signal_unsubscribe(music->bus, music->subscription);
    g_hash_table_unref(music->players);
    g_clear_object(&music->bus);
    g_free(music->selected);
    g_mutex_clear(&music->lock);
    g_free(music);
}

static void
copy_label(char *dest, gsize size, const char *value)
{
    g_strlcpy(dest, value, size);
    char *end = NULL;
    if (!g_utf8_validate(dest, -1, (const char **)&end))
        *end = 0;
    g_strdelimit(dest, "\r\n\t", ' ');
}

void
music_snapshot(Music *music, MusicInfo *info)
{
    GHashTableIter iter;
    gpointer key, value;
    const char *selected = NULL;
    Player *best = NULL;
    int score = 0;
    *info = (MusicInfo) {
        .title = "No player",
        .status = "Open a music app"
    };

    g_hash_table_iter_init(&iter, music->players);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        Player *player = value;
        if (!player->proxy)
            continue;

        g_autoptr(GVariant) status = g_dbus_proxy_get_cached_property(player->proxy, "PlaybackStatus");
        if (!status || !g_variant_is_of_type(status, G_VARIANT_TYPE_STRING))
            continue;

        const char *state = g_variant_get_string(status, NULL);
        int rank = !strcmp(state, "Playing") ? 3 : !strcmp(state, "Paused") ? 2 : 1;
        if (rank < score || (rank == score && g_strcmp0(key, music->selected)))
            continue;

        score = rank;
        selected = key;
        best = player;
        info->playing = rank == 3;
        g_strlcpy(info->status, rank == 3 ? "Playing" : rank == 2 ? "Paused" : "Stopped",
                  sizeof info->status);
    }

    if (g_strcmp0(selected, music->selected)) {
        g_mutex_lock(&music->lock);
        g_free(music->selected);
        music->selected = g_strdup(selected);
        g_mutex_unlock(&music->lock);
    }

    if (!best) {
        art_update(music, NULL);
        return;
    }

    g_autoptr(GVariant) meta = g_dbus_proxy_get_cached_property(best->proxy, "Metadata");
    read_progress(best, score > 1 ? meta : NULL, info);
    const char *title = NULL;
    const char *url = NULL;
    g_auto(GStrv) artists = NULL;
    if (meta && g_variant_is_of_type(meta, G_VARIANT_TYPE_VARDICT)) {
        g_variant_lookup(meta, "mpris:artUrl", "&s", &url);
        g_variant_lookup(meta, "xesam:title", "&s", &title);
        if (g_variant_lookup(meta, "xesam:artist", "^as", &artists)) {
            g_autofree char *joined = g_strjoinv(", ", artists);
            copy_label(info->artist, sizeof info->artist, joined);
        }
    }

    info->art = art_update(music, url);
    copy_label(info->title, sizeof info->title, title && *title ? title : "No track");
}

void
music_command(Music *music, const char *method)
{
    g_mutex_lock(&music->lock);
    if (music->selected)
        g_dbus_connection_call(music->bus, music->selected, PATH, PLAYER, method,
                               NULL, NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START,
                               2000, NULL, NULL, NULL);
    g_mutex_unlock(&music->lock);
}
