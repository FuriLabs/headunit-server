/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef TELEPHONY_H
#define TELEPHONY_H

#include <glib.h>

#define CONTACT_PAGE_SIZE 8

typedef enum {
    CALL_NONE,
    CALL_DIAL,
    CALL_ANSWER,
    CALL_CONTACTS,
    CALL_HISTORY,
    CALL_HANGUP
} CallRequest;

typedef struct telephony Telephony;

typedef struct {
    guint generation;
    gint32 serial;
    char path[256];
    char number[128];
    char name[160];
    char state[32];
    char error[96];
    gboolean can_dial;
    gboolean busy;
} CallInfo;

typedef struct {
    guint revision;
    guint index;
    char name[160];
    char number[41];
} Contact;

typedef struct {
    char direction[16];
    char date[48];
    int minute;
} CallDetails;

typedef struct {
    Contact rows[CONTACT_PAGE_SIZE];
    CallDetails details[CONTACT_PAGE_SIZE];
    guint offset;
    guint total;
    guint revision;
    char status[64];
} ContactPage;

/**
 * Load a page of contacts or recent calls from the Telephony daemon.
 *
 * @param telephony Telephony client
 * @param recents Show call history instead of the address book
 * @param[in,out] page Requested offset and current contact rows
 */
void
telephony_contacts(Telephony *telephony, gboolean recents, ContactPage *page);

/**
 * Connect to the Telephony daemon on the session bus.
 *
 * @return Telephony client
 */
Telephony *
telephony_new(void);

/**
 * Dispatch a user request and update the display.
 *
 * @param telephony Telephony client
 * @param request One pending action or CALL_NONE
 * @param contact Selected saved number for outgoing calls, otherwise NULL
 * @param[in,out] info Previous displayed target and updated snapshot
 */
void
telephony_update(Telephony *telephony, CallRequest request, const Contact *contact, CallInfo *info);

/**
 * Stop monitoring the Telephony daemon and release the client.
 *
 * @param telephony Telephony client
 */
void
telephony_free(Telephony *telephony);

#endif
