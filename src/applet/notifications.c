/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/notifications.h"

#include <gio/gio.h>

#define NOTIFY_IFACE "org.freedesktop.Notifications"
#define NOTIFY_PATH "/org/freedesktop/Notifications"

typedef struct {
    GMutex lock;
    struct {
        NotificationItem item;
        gint64 received;
        guint32 replaces;
    } recent[NOTIFICATION_LIMIT];
    guint count;
    guint64 latest;
} Inbox;

struct notifications {
    GDBusConnection *bus;
    guint filter;
    Inbox *inbox;
};

static void
inbox_clear(gpointer data)
{
    Inbox *inbox = data;
    g_mutex_clear(&inbox->lock);
}

static void
inbox_unref(gpointer data)
{
    g_atomic_rc_box_release_full(data, inbox_clear);
}

static const char *
tag_end(const char *value, gboolean *space)
{
    static const char * const tags[] = {
        "b", "i", "u", "s", "a", "img", "span", "strong", "em", "small",
        "big", "tt", "font", "sub", "sup", "br", "p", "div"
    };

    const char *name = value + 1;
    if (*name == '/')
        name++;

    const char *end = name;
    while (g_ascii_isalpha(*end))
        end++;

    if (*end != '>' && *end != '/' && !g_ascii_isspace(*end))
        return NULL;

    for (gsize i = 0; i < G_N_ELEMENTS(tags); i++) {
        if (strlen(tags[i]) != (gsize)(end - name) ||
            g_ascii_strncasecmp(name, tags[i], end - name))
            continue;

        /* A quoted attribute can contain '>' without ending the tag. */
        char quote = 0;
        for (const char *p = end; *p; p++) {
            if (quote) {
                if (*p == quote)
                    quote = 0;
            } else if (*p == '"' || *p == '\'') {
                quote = *p;
            } else if (*p == '<') {
                return NULL;
            } else if (*p == '>') {
                *space = !strcmp(tags[i], "br") || !strcmp(tags[i], "p") ||
                         !strcmp(tags[i], "div");
                return p + 1;
            }
        }

        break;
    }

    return NULL;
}

static const char *
entity_end(const char *value, gunichar *character)
{
    static const struct {
        const char *name;
        gunichar character;
    } entities[] = {
        { "&amp;", '&' },
        { "&lt;", '<' },
        { "&gt;", '>' },
        { "&quot;", '"' },
        { "&apos;", '\'' },
        { "&nbsp;", ' ' },
        { "&ndash;", 0x2013 },
        { "&mdash;", 0x2014 },
        { "&hellip;", 0x2026 },
        { "&bull;", 0x2022 },
        { "&lsquo;", 0x2018 },
        { "&rsquo;", 0x2019 },
        { "&ldquo;", 0x201c },
        { "&rdquo;", 0x201d }
    };

    for (gsize i = 0; i < G_N_ELEMENTS(entities); i++) {
        if (g_str_has_prefix(value, entities[i].name)) {
            *character = entities[i].character;
            return value + strlen(entities[i].name);
        }
    }

    if (value[1] != '#')
        return NULL;

    const char *p = value + 2;
    gboolean hex = *p == 'x' || *p == 'X';
    if (hex)
        p++;

    const char *start = p;
    guint code = 0;
    while (hex ? g_ascii_isxdigit(*p) : g_ascii_isdigit(*p)) {
        code = code * (hex ? 16 : 10) + g_ascii_xdigit_value(*p++);
        if (code > 0x10ffff)
            return NULL;
    }

    if (p != start && *p == ';' && code && g_unichar_validate(code)) {
        *character = code;
        return p + 1;
    }

    return NULL;
}

static void
plain_text(const char *value, char *dest, gsize size)
{
    if (!size)
        return;

    gsize used = 0;
    gboolean space = FALSE;

    while (*value && used < size - 1) {
        gunichar character = g_utf8_get_char(value);
        const char *next = g_utf8_next_char(value);
        if (character == '<') {
            gboolean separates = FALSE;
            const char *end = tag_end(value, &separates);
            if (end) {
                space |= separates;
                value = end;
                continue;
            }
        } else if (character == '&') {
            const char *end = entity_end(value, &character);
            if (end)
                next = end;
        }
        value = next;

        if (g_unichar_isspace(character)) {
            space = TRUE;
            continue;
        }
        if (g_unichar_type(character) == G_UNICODE_CONTROL)
            continue;

        char encoded[6];
        int length = g_unichar_to_utf8(character, encoded);
        if (used + (space && used) + length >= size)
            break;

        if (space && used)
            dest[used++] = ' ';
        memcpy(dest + used, encoded, length);
        used += length;
        space = FALSE;
    }

    dest[used] = 0;
}

static void
read_field(GVariant *args, guint index, char *dest, gsize size)
{
    const char *value;
    g_variant_get_child(args, index, "&s", &value);
    plain_text(value, dest, size);
}

static GDBusMessage *
observe(GDBusConnection *bus, GDBusMessage *message, gboolean incoming, gpointer data)
{
    (void)bus;
    Inbox *inbox = data;

    if (!incoming || g_dbus_message_get_message_type(message) != G_DBUS_MESSAGE_TYPE_METHOD_CALL)
        return message;

    GVariant *args = g_dbus_message_get_body(message);
    if (!g_strcmp0(g_dbus_message_get_interface(message), NOTIFY_IFACE) &&
        !g_strcmp0(g_dbus_message_get_path(message), NOTIFY_PATH) &&
        !g_strcmp0(g_dbus_message_get_member(message), "Notify") &&
        args && g_variant_is_of_type(args, G_VARIANT_TYPE("(susssasa{sv}i)"))) {
        NotificationItem info = { 0 };
        read_field(args, 0, info.app, sizeof info.app);
        read_field(args, 3, info.title, sizeof info.title);
        read_field(args, 4, info.body, sizeof info.body);
        guint32 replaces;
        g_variant_get_child(args, 1, "u", &replaces);

        g_mutex_lock(&inbox->lock);
        guint position = 0;
        while (position < inbox->count) {
            const NotificationItem *old = &inbox->recent[position].item;
            if (!g_strcmp0(info.app, old->app) &&
                ((replaces && replaces == inbox->recent[position].replaces) ||
                 (!g_strcmp0(info.title, old->title) && !g_strcmp0(info.body, old->body))))
                break;

            position++;
        }

        if (position == inbox->count && inbox->count < NOTIFICATION_LIMIT)
            inbox->count++;

        for (guint i = MIN(position, NOTIFICATION_LIMIT - 1); i > 0; i--)
            inbox->recent[i] = inbox->recent[i - 1];

        info.serial = ++inbox->latest;
        inbox->recent[0].item = info;
        inbox->recent[0].received = g_get_monotonic_time();
        inbox->recent[0].replaces = replaces;
        g_mutex_unlock(&inbox->lock);
    }

    g_object_unref(message);
    return NULL;
}

Notifications *
notifications_new(void)
{
    Notifications *n = g_new0(Notifications, 1);
    n->inbox = g_atomic_rc_box_new0(Inbox);
    g_mutex_init(&n->inbox->lock);
    g_autoptr(GError) error = NULL;

    g_autofree char *address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, NULL, &error);
    if (address)
        n->bus = g_dbus_connection_new_for_address_sync(address,
                                                        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                                        NULL,
                                                        NULL,
                                                        &error);

    if (n->bus) {
        const char *rules[] = {
            "type='method_call',path='" NOTIFY_PATH "',interface='" NOTIFY_IFACE "',member='Notify'",
            NULL
        };

        n->filter = g_dbus_connection_add_filter(n->bus,
                                                 observe,
                                                 g_atomic_rc_box_acquire(n->inbox),
                                                 inbox_unref);
        g_autoptr(GVariant) result = g_dbus_connection_call_sync(n->bus,
                                                                 "org.freedesktop.DBus",
                                                                 "/org/freedesktop/DBus",
                                                                 "org.freedesktop.DBus.Monitoring",
                                                                 "BecomeMonitor",
                                                                 g_variant_new("(^asu)", rules, 0u),
                                                                 G_VARIANT_TYPE_UNIT,
                                                                 G_DBUS_CALL_FLAGS_NONE,
                                                                 2000,
                                                                 NULL,
                                                                 &error);
        if (result)
            return n;

        g_dbus_connection_remove_filter(n->bus, n->filter);
        g_dbus_connection_close(n->bus, NULL, NULL, NULL);
        g_clear_object(&n->bus);
    }

    g_warning("Notification monitor unavailable: %s", error->message);
    return n;
}

void
notifications_snapshot(Notifications *n, NotificationInfo *info)
{
    Inbox *box = n->inbox;
    g_mutex_lock(&box->lock);
    gint64 now = g_get_monotonic_time();
    const gint64 interval = 5 * G_TIME_SPAN_SECOND;
    *info = (NotificationInfo){ 0 };

    while (box->count && now - box->recent[box->count - 1].received >= 60 * G_TIME_SPAN_SECOND) {
        box->count--;
        box->recent[box->count].item = (NotificationItem){ 0 };
    }

    if (box->count && box->recent[0].item.serial == box->latest &&
        now - box->recent[0].received < interval) {
        info->banner = TRUE;
        info->current = box->recent[0].item;
    }

    info->count = box->count;

    for (guint i = 0; i < box->count; i++)
        info->items[i] = box->recent[i].item;

    if (box->count)
        info->highlight = ((now - box->recent[0].received) / interval) % box->count;

    g_mutex_unlock(&box->lock);
}

void
notifications_dismiss(Notifications *n, guint64 serial, gboolean older)
{
    Inbox *box = n->inbox;
    g_mutex_lock(&box->lock);
    guint kept = 0;

    for (guint i = 0; i < box->count; i++) {
        guint64 id = box->recent[i].item.serial;
        if (id == serial || (older && id < serial))
            continue;

        box->recent[kept++] = box->recent[i];
    }

    while (box->count > kept)
        box->recent[--box->count].item = (NotificationItem){ 0 };

    g_mutex_unlock(&box->lock);
}

void
notifications_free(Notifications *n)
{
    if (n->bus) {
        g_dbus_connection_remove_filter(n->bus, n->filter);
        g_dbus_connection_close(n->bus, NULL, NULL, NULL);
        g_object_unref(n->bus);
    }

    inbox_unref(n->inbox);
    g_free(n);
}
