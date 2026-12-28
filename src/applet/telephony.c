/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/telephony.h"

#include <gio/gio.h>
#include <json-glib/json-glib.h>
#include <string.h>

#define DAEMON "io.furios.Telephony.Daemon"
#define OBJECT_PATH "/io/furios/Telephony/Daemon"

#define HISTORY_LIMIT 100

typedef struct {
    char number[41];
    char name[160];
    CallDetails details;
} RecentCall;

struct telephony {
    GDBusConnection *bus;
    GCancellable *cancel;
    guint watch;
    guint subscription;
    guint generation;
    char *owner;
    CallInfo current;
    GArray *contacts;
    GHashTable *by_number;
    GArray *history;
    gboolean history_dirty;
    gboolean loading_history;
    gint64 retry_history;
    guint history_revision;
    gboolean loading_contacts;
    gboolean contacts_dirty;
    gboolean contacts_failed;
    gint64 retry_contacts;
    guint revision;
    gboolean dirty;
    gboolean reading;
    gboolean pending;
    gboolean confirming;
    gint64 next_read;
    gint64 error_until;
    char error[96];
};

typedef struct {
    Telephony *client;
    guint generation;
    CallRequest request;
} Operation;

static void
copy_text(char *dest, gsize size, const char *value)
{
    const char *end;
    g_strlcpy(dest, value, size);
    if (!g_utf8_validate(dest, -1, &end))
        dest[end - dest] = 0;
    g_strdelimit(dest, "\r\n\t", ' ');
}

static CallInfo
parse_state(GVariant *reply)
{
    CallInfo info = { 0 };
    g_autoptr(GVariant) state = g_variant_get_child_value(reply, 0);
    g_autoptr(GVariant) calls = g_variant_lookup_value(state, "calls", G_VARIANT_TYPE_VARDICT);
    if (!calls || !g_variant_lookup(state, "can_dial", "b", &info.can_dial)) {
        g_strlcpy(info.error, "Invalid Telephony state", sizeof info.error);
        return info;
    }

    GVariantIter iter;
    const char *path;
    GVariant *props;
    int best = 0;
    g_variant_iter_init(&iter, calls);
    while (g_variant_iter_next(&iter, "{&sv}", &path, &props)) {
        g_autoptr(GVariant) entry = props;
        const char *status, *number = "";
        if (!*path || strlen(path) >= sizeof info.path ||
            !g_variant_is_of_type(entry, G_VARIANT_TYPE_VARDICT) ||
            !g_variant_lookup(entry, "state", "&s", &status) ||
            !strcmp(status, "disconnected"))
            continue;

        int rank = !strcmp(status, "incoming") ? 4 : !strcmp(status, "waiting") ? 3 :
                   !strcmp(status, "held") ? 1 : 2;
        if (rank <= best)
            continue;
        best = rank;
        info.serial = 0;
        g_variant_lookup(entry, "serial", "i", &info.serial);
        gboolean anonymous = FALSE;
        const char *direction = "";
        g_variant_lookup(entry, "anonymous", "b", &anonymous);
        g_variant_lookup(entry, "direction", "&s", &direction);
        if (anonymous && strcmp(direction, "outgoing"))
            number = "Private caller";
        else
            g_variant_lookup(entry, "number", "&s", &number);

        g_strlcpy(info.path, path, sizeof info.path);
        copy_text(info.state, sizeof info.state, status);
        copy_text(info.number, sizeof info.number, *number ? number : "Unknown caller");
    }

    if (*info.path) {
        info.can_dial = FALSE;
    } else if (!info.can_dial) {
        const char *reason = "";
        g_variant_lookup(state, "dial_description", "&s", &reason);
        copy_text(info.error, sizeof info.error, *reason ? reason : "Calling unavailable");
    }

    return info;
}

static gboolean
contact_number(const char *value, char *number, gsize size)
{
    gsize n = 0;
    for (; *value; value++) {
        if (strchr(" ()-.\t", *value))
            continue;

        if (n + 1 >= size || !(g_ascii_isdigit(*value) || (!n && *value == '+')))
            return FALSE;

        number[n++] = *value;
    }

    number[n] = 0;
    return n && g_ascii_isdigit(number[n - 1]);
}

static const char *
string_value(JsonNode *node)
{
    return node && json_node_get_value_type(node) == G_TYPE_STRING ?
           json_node_get_string(node) : NULL;
}

static JsonArray *
parse_list(GVariant *reply)
{
    const char *data;
    g_variant_get(reply, "(&s)", &data);
    g_autoptr(JsonParser) parser = json_parser_new();
    if (!json_parser_load_from_data(parser, data, -1, NULL))
        return NULL;

    JsonNode *root = json_parser_get_root(parser);
    if (!root || !JSON_NODE_HOLDS_ARRAY(root))
        return NULL;

    return json_array_ref(json_node_get_array(root));
}

static GArray *
parse_contacts(GVariant *reply)
{
    g_autoptr(JsonArray) people = parse_list(reply);
    if (!people)
        return NULL;

    GArray *contacts = g_array_new(FALSE, FALSE, sizeof(Contact));
    for (guint i = 0; i < json_array_get_length(people); i++) {
        JsonNode *node = json_array_get_element(people, i);
        if (!JSON_NODE_HOLDS_OBJECT(node))
            continue;

        JsonObject *person = json_node_get_object(node);
        const char *name = string_value(json_object_get_member(person, "name"));
        char number[41];
        if (!name || !*name || contact_number(name, number, sizeof number))
            name = "Unnamed contact";

        JsonNode *phones = json_object_get_member(person, "numbers");
        if (!phones || !JSON_NODE_HOLDS_ARRAY(phones))
            continue;

        JsonArray *numbers = json_node_get_array(phones);
        for (guint j = 0; j < json_array_get_length(numbers); j++) {
            const char *phone = string_value(json_array_get_element(numbers, j));
            Contact contact = { 0 };
            if (!phone || !contact_number(phone, contact.number, sizeof contact.number))
                continue;

            copy_text(contact.name, sizeof contact.name, name);
            g_array_append_val(contacts, contact);
        }
    }

    return contacts;
}

static const char *
number_key(const char *number)
{
    if (g_str_has_prefix(number, "00") && strlen(number) > 8)
        return number + 2;

    return *number == '+' ? number + 1 : number;
}

static void
index_contacts(Telephony *t)
{
    for (guint i = 0; t->contacts && i < t->contacts->len; i++) {
        Contact *contact = &g_array_index(t->contacts, Contact, i);
        contact->revision = t->revision;
        contact->index = i;
        const char *key = number_key(contact->number);
        if (!g_hash_table_contains(t->by_number, key))
            g_hash_table_insert(t->by_number, (gpointer)key, contact);
    }
}

static const Contact *
resolve_contact(Telephony *t, const char *number)
{
    if (t->contacts_dirty || t->loading_contacts)
        return NULL;

    const char *key = number_key(number);
    const Contact *saved = g_hash_table_lookup(t->by_number, key);
    if (saved)
        return saved;

    if (*key == '1' && strlen(key) == 11 && key[1] >= '2' && key[4] >= '2') {
        saved = g_hash_table_lookup(t->by_number, key + 1);
        if (saved && !strcmp(saved->number, key + 1))
            return saved;
    }

    return NULL;
}

static GArray *
parse_history(GVariant *reply)
{
    g_autoptr(JsonArray) calls = parse_list(reply);
    if (!calls)
        return NULL;

    g_autoptr(GTimeZone) zone = g_time_zone_new_local();
    GArray *history = g_array_new(FALSE, FALSE, sizeof(RecentCall));
    for (guint i = 0; i < json_array_get_length(calls) && history->len < HISTORY_LIMIT; i++) {
        JsonNode *node = json_array_get_element(calls, i);
        if (!JSON_NODE_HOLDS_OBJECT(node))
            continue;

        JsonObject *entry = json_node_get_object(node);
        const char *number = string_value(json_object_get_member(entry, "number"));
        const char *name = string_value(json_object_get_member(entry, "name"));
        const char *direction = string_value(json_object_get_member(entry, "direction"));
        const char *stamp = string_value(json_object_get_member(entry, "timestamp"));
        JsonNode *anonymous = json_object_get_member(entry, "anonymous");
        gboolean private = anonymous && json_node_get_value_type(anonymous) == G_TYPE_BOOLEAN &&
                           json_node_get_boolean(anonymous);
        RecentCall call = { 0 };
        char digits[41];
        if (private && g_strcmp0(direction, "outgoing") && g_strcmp0(direction, "cancelled")) {
            name = "Private caller";
        } else {
            if (number && contact_number(number, digits, sizeof digits))
                copy_text(call.number, sizeof call.number, digits);
            if (!name || !*name || !strcmp(name, "Unknown") || contact_number(name, digits, sizeof digits))
                name = "Unknown caller";
        }

        copy_text(call.name, sizeof call.name, name);
        copy_text(call.details.direction, sizeof call.details.direction, direction ? direction : "");
        g_autoptr(GDateTime) time = stamp ? g_date_time_new_from_iso8601(stamp, zone) : NULL;
        if (time) {
            g_autoptr(GDateTime) local = g_date_time_to_local(time);
            g_autofree char *date = g_date_time_format(local, "%b %-d, %Y");
            copy_text(call.details.date, sizeof call.details.date, date);
            call.details.minute = g_date_time_get_hour(local) * 60 + g_date_time_get_minute(local);
        }

        g_array_append_val(history, call);
    }

    return history;
}

static void
completed(GObject *source, GAsyncResult *result, gpointer data)
{
    Operation *op = data;
    Telephony *t = op->client;
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source),
                                                              result,
                                                              &error);
    gint64 now = g_get_monotonic_time();
    if (op->generation == t->generation) {
        if (op->request == CALL_CONTACTS) {
            t->loading_contacts = FALSE;
            g_hash_table_remove_all(t->by_number);
            g_clear_pointer(&t->contacts, g_array_unref);
            t->contacts = reply ? parse_contacts(reply) : NULL;
            t->contacts_failed = !t->contacts;
            t->retry_contacts = now + 10 * G_TIME_SPAN_SECOND;
            t->revision++;
            index_contacts(t);
        } else if (op->request == CALL_HISTORY) {
            t->loading_history = FALSE;
            g_clear_pointer(&t->history, g_array_unref);
            t->history = reply ? parse_history(reply) : NULL;
            t->retry_history = now + 10 * G_TIME_SPAN_SECOND;
            t->history_revision++;
        } else if (op->request == CALL_NONE) {
            t->reading = FALSE;
            if (!t->dirty) {
                t->confirming = FALSE;
                t->current = reply ? parse_state(reply) :
                             (CallInfo){ .error = "Telephony unavailable" };
                t->current.generation = t->generation;
                t->next_read = now + (reply && !*t->current.path ? 15 : 3) * G_TIME_SPAN_SECOND;
            }
        } else {
            gboolean ok = reply != NULL;
            const char *message = "";
            if (ok && op->request == CALL_DIAL)
                g_variant_get(reply, "(b&s)", &ok, &message);

            if (!ok) {
                copy_text(t->error, sizeof t->error, *message ? message : "Call request failed");
                t->error_until = now + 5 * G_TIME_SPAN_SECOND;
            }

            t->pending = FALSE;
            t->confirming = ok;
            t->dirty = TRUE;
        }
    }
    g_atomic_rc_box_release(t);
    g_free(op);
}

static void
send_request(Telephony *t, CallRequest request, const char *method,
             GVariant *args, const GVariantType *reply_type)
{
    Operation *op = g_new0(Operation, 1);
    op->client = g_atomic_rc_box_acquire(t);
    op->generation = t->generation;
    op->request = request;
    g_dbus_connection_call(t->bus,
                           t->owner,
                           OBJECT_PATH,
                           DAEMON,
                           method,
                           args,
                           reply_type,
                           G_DBUS_CALL_FLAGS_NO_AUTO_START,
                           request == CALL_NONE ? 4000 : 30000,
                           t->cancel,
                           completed,
                           op);
}

static void
changed(GDBusConnection *bus, const char *sender, const char *path, const char *iface,
        const char *signal, GVariant *args, gpointer data)
{
    (void)bus;
    (void)path;
    (void)iface;
    (void)args;

    Telephony *t = data;

    if (g_strcmp0(sender, t->owner))
        return;

    if (!strcmp(signal, "ContactsChanged"))
        t->contacts_dirty = TRUE;
    if (!strcmp(signal, "HistoryChanged") || !strcmp(signal, "CallRemoved"))
        t->history_dirty = TRUE;
    if (!strcmp(signal, "IncomingCall") || !strcmp(signal, "CallChanged") ||
        !strcmp(signal, "CallRemoved") || !strcmp(signal, "CapabilityChanged") ||
        !strcmp(signal, "ModemStateChanged"))
        t->dirty = TRUE;
}

static void
owner_changed(Telephony *t, const char *owner)
{
    g_hash_table_remove_all(t->by_number);
    g_clear_pointer(&t->history, g_array_unref);
    t->history_dirty = TRUE;
    t->loading_history = FALSE;
    g_clear_pointer(&t->contacts, g_array_unref);
    t->revision++;
    t->contacts_dirty = TRUE;
    t->contacts_failed = FALSE;
    t->loading_contacts = FALSE;
    t->generation++;
    g_free(t->owner);
    t->owner = g_strdup(owner);
    t->reading = t->pending = t->confirming = FALSE;
    t->dirty = owner != NULL;
    t->error_until = 0;
    t->current = (CallInfo) {
        .generation = t->generation
    };
    g_strlcpy(t->current.error, owner ? "Connecting..." : "Telephony unavailable",
              sizeof t->current.error);
}

static void
appeared(GDBusConnection *bus, const char *name, const char *owner, gpointer data)
{
    (void)bus;
    (void)name;
    owner_changed(data, owner);
}

static void
vanished(GDBusConnection *bus, const char *name, gpointer data)
{
    (void)bus;
    (void)name;
    owner_changed(data, NULL);
}

Telephony *
telephony_new(void)
{
    Telephony *t = g_atomic_rc_box_new0(Telephony);
    t->by_number = g_hash_table_new(g_str_hash, g_str_equal);
    t->cancel = g_cancellable_new();
    t->bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    owner_changed(t, NULL);
    if (t->bus) {
        g_dbus_connection_set_exit_on_close(t->bus, FALSE);
        t->subscription = g_dbus_connection_signal_subscribe(t->bus,
                                                             DAEMON,
                                                             DAEMON,
                                                             NULL,
                                                             OBJECT_PATH,
                                                             NULL,
                                                             G_DBUS_SIGNAL_FLAGS_NONE,
                                                             changed,
                                                             t,
                                                             NULL);
        t->watch = g_bus_watch_name_on_connection(t->bus,
                                                  DAEMON,
                                                  G_BUS_NAME_WATCHER_FLAGS_AUTO_START,
                                                  appeared,
                                                  vanished,
                                                  t,
                                                  NULL);
    }

    return t;
}

static void
dispatch(Telephony *t, CallRequest request, const Contact *contact, const CallInfo *shown)
{
    const CallInfo *current = &t->current;
    if (!t->owner || t->pending || t->confirming || request == CALL_NONE ||
        shown->generation != current->generation || shown->serial != current->serial ||
        strcmp(shown->path, current->path) || strcmp(shown->state, current->state))
        return;

    if (request == CALL_DIAL && current->can_dial && !*current->path) {
        if (!contact || t->contacts_dirty || t->loading_contacts || !t->contacts ||
            contact->revision != t->revision || contact->index >= t->contacts->len)
            return;

        const Contact *saved = &g_array_index(t->contacts, Contact, contact->index);
        if (strcmp(saved->number, contact->number) || strcmp(saved->name, contact->name))
            return;

        send_request(t,
                     request,
                     "Dial",
                     g_variant_new("(sb)", saved->number, FALSE),
                     G_VARIANT_TYPE("(bs)"));
    } else if (*current->path && (request == CALL_HANGUP ||
               (request == CALL_ANSWER && (!strcmp(current->state, "incoming") ||
                                           !strcmp(current->state, "waiting"))))) {
        send_request(t,
                     request,
                     request == CALL_ANSWER ? "Answer" : "Hangup",
                     g_variant_new("(s)", current->path),
                     G_VARIANT_TYPE_UNIT);
    } else {
        return;
    }

    t->pending = TRUE;
    t->error_until = 0;
}

static void
load_contacts(Telephony *t)
{
    if (!t->owner || t->loading_contacts)
        return;

    if (!t->contacts_dirty && (!t->contacts_failed || g_get_monotonic_time() < t->retry_contacts))
        return;

    t->contacts_dirty = FALSE;
    t->loading_contacts = TRUE;
    send_request(t,
                 CALL_CONTACTS,
                 "GetContacts",
                 g_variant_new("(s)", ""),
                 G_VARIANT_TYPE("(s)"));
}

void
telephony_update(Telephony *telephony, CallRequest request, const Contact *contact, CallInfo *info)
{
    gint64 now = g_get_monotonic_time();
    dispatch(telephony, request, contact, info);
    if (telephony->owner && !telephony->reading &&
        (telephony->dirty || now >= telephony->next_read)) {
        telephony->dirty = FALSE;
        telephony->reading = TRUE;
        send_request(telephony,
                     CALL_NONE,
                     "GetTelephonyState",
                     NULL,
                     G_VARIANT_TYPE("(a{sv})"));
    }

    *info = telephony->current;
    if (*info->path) {
        load_contacts(telephony);
        char number[41];
        if (contact_number(info->number, number, sizeof number)) {
            const Contact *saved = resolve_contact(telephony, number);
            if (saved)
                copy_text(info->name, sizeof info->name, saved->name);
        }
    }

    info->busy = telephony->pending || telephony->confirming;
    if (now < telephony->error_until)
        g_strlcpy(info->error, telephony->error, sizeof info->error);
}

static void
recent_calls(Telephony *t, ContactPage *page, guint offset)
{
    page->revision += t->history_revision;
    if (!t->loading_history && (t->history_dirty ||
        (!t->history && g_get_monotonic_time() >= t->retry_history))) {
        t->history_dirty = FALSE;
        t->loading_history = TRUE;
        send_request(t,
                     CALL_HISTORY,
                     "GetCallHistory",
                     g_variant_new("(i)", HISTORY_LIMIT),
                     G_VARIANT_TYPE("(s)"));
    }

    if (!t->history || !t->history->len) {
        copy_text(page->status, sizeof page->status,
                  t->loading_history ? "Loading recent calls..." :
                  t->history ? "No recent calls" : "Could not load recent calls");
        return;
    }

    page->total = t->history->len;
    page->offset = offset < page->total ? offset : 0;
    for (guint i = 0; i < CONTACT_PAGE_SIZE && page->offset + i < page->total; i++) {
        const RecentCall *call = &g_array_index(t->history, RecentCall, page->offset + i);
        const Contact *saved = resolve_contact(t, call->number);
        if (saved)
            page->rows[i] = *saved;
        else
            copy_text(page->rows[i].name, sizeof page->rows[i].name, call->name);

        page->details[i] = call->details;
    }
}

void
telephony_contacts(Telephony *telephony, gboolean recents, ContactPage *page)
{
    guint offset = page->offset;
    *page = (ContactPage) {
        .revision = telephony->revision
    };

    if (!telephony->owner) {
        copy_text(page->status, sizeof page->status, "Telephony unavailable");
        return;
    }

    load_contacts(telephony);
    if (recents) {
        recent_calls(telephony, page, offset);
        return;
    }

    if (telephony->contacts_failed && !telephony->loading_contacts) {
        copy_text(page->status, sizeof page->status, "Could not load contacts");
        return;
    }

    if (telephony->loading_contacts || !telephony->contacts || !telephony->contacts->len) {
        copy_text(page->status, sizeof page->status,
                  telephony->loading_contacts ? "Loading contacts..." : "No phone numbers");
        return;
    }

    page->total = telephony->contacts->len;
    page->offset = offset < page->total ? offset : 0;
    guint count = MIN(CONTACT_PAGE_SIZE, page->total - page->offset);

    memcpy(page->rows, &g_array_index(telephony->contacts, Contact, page->offset),
           count * sizeof(Contact));
}

void
telephony_free(Telephony *telephony)
{
    g_clear_pointer(&telephony->by_number, g_hash_table_unref);
    g_clear_pointer(&telephony->history, g_array_unref);
    g_clear_pointer(&telephony->contacts, g_array_unref);
    telephony->generation++;
    g_cancellable_cancel(telephony->cancel);

    if (telephony->watch)
        g_bus_unwatch_name(telephony->watch);

    if (telephony->subscription)
        g_dbus_connection_signal_unsubscribe(telephony->bus, telephony->subscription);

    g_clear_object(&telephony->cancel);
    g_clear_object(&telephony->bus);
    g_free(telephony->owner);
    g_atomic_rc_box_release(telephony);
}
