/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/settings.h"
#include "applet/widgets.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <webp/decode.h>

#ifndef HEADUNIT_VERSION
#define HEADUNIT_VERSION "development"
#endif

struct preferences {
    char *pretty_name;
    char *version;
    GSettings *app;
    GSettings *desktop;
    GSettings *background;
    gboolean have_clock;
    gboolean have_accent;
    gboolean have_dark;
    GTask *task;
    char *uri;
    gint dirty;
};

static unsigned
accent_color(const char *name, gboolean light)
{
    static const struct {
        const char *name;
        unsigned dark;
        unsigned light;
    } colors[] = {
        { "blue", 0x99c1f1, 0x1c60ab },
        { "teal", 0x77dfd5, 0x006961 },
        { "green", 0x8ce6a8, 0x147440 },
        { "yellow", 0xf9e087, 0x795900 },
        { "orange", 0xffbe81, 0x914900 },
        { "red", 0xff9397, 0xac2737 },
        { "pink", 0xffabd4, 0xa52b69 },
        { "purple", 0xc6afff, 0x6943b3 },
        { "slate", 0xc2cdd9, 0x495b70 }
    };

    for (guint i = 0; i < G_N_ELEMENTS(colors); i++) {
        if (g_strcmp0(name, colors[i].name) == 0)
            return light ? colors[i].light : colors[i].dark;
    }

    return light ? LIGHT_ACCENT : COLOR_ACCENT;
}

GSettings *
headunit_settings(const char *key)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    g_autoptr(GSettingsSchemaSource) local = NULL;
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);

    if (exe) {
        g_autofree char *dir = g_path_get_dirname(exe);
        g_autofree char *data = g_build_filename(dir, "data", NULL);
        local = g_settings_schema_source_new_from_directory(data, source, FALSE, NULL);
        if (local)
            source = local;
    }

    if (!source)
        return NULL;

    g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, "io.furios.headunit", TRUE);
    return schema && (!key || g_settings_schema_has_key(schema, key)) ?
           g_settings_new_full(schema, NULL, NULL) : NULL;
}

static GSettings *
open_settings(const char *id, const char *key, const char *optional, gboolean *available)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    if (!source)
        return NULL;

    g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, id, TRUE);
    if (!schema || !g_settings_schema_has_key(schema, key))
        return NULL;

    *available = g_settings_schema_has_key(schema, optional);
    return g_settings_new_full(schema, NULL, NULL);
}

static void
changed(GSettings *settings, const char *key, gpointer data)
{
    (void)settings;
    (void)key;
    Preferences *prefs = data;
    g_atomic_int_set(&prefs->dirty, TRUE);
}

static void
release_surface(gpointer data)
{
    cairo_surface_destroy(data);
}

static void
release_pixels(guchar *pixels, gpointer data)
{
    (void)data;
    WebPFree(pixels);
}

static GdkPixbuf *
load_image(const char *path)
{
    g_autoptr(GdkPixbuf) image = gdk_pixbuf_new_from_file_at_scale(path, 2560, 2560, TRUE, NULL);
    if (image)
        return g_steal_pointer(&image);

    g_autoptr(GMappedFile) file = g_mapped_file_new(path, FALSE, NULL);
    if (!file)
        return NULL;

    const uint8_t *bytes = (const uint8_t *)g_mapped_file_get_contents(file);
    gsize length = g_mapped_file_get_length(file);
    int w, h;
    if (!WebPGetInfo(bytes, length, &w, &h) || (gint64)w * h > 40000000)
        return NULL;

    uint8_t *rgb = WebPDecodeRGB(bytes, length, &w, &h);
    if (!rgb)
        return NULL;

    return gdk_pixbuf_new_from_data(rgb, GDK_COLORSPACE_RGB, FALSE, 8, w, h, w * 3,
                                    release_pixels, NULL);
}

static void
load_wallpaper(GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
    (void)source;
    (void)cancel;

    g_autofree char *path = g_filename_from_uri(data, NULL, NULL);
    g_autoptr(GdkPixbuf) image = path ? load_image(path) : NULL;
    if (!image) {
        g_task_return_pointer(task, NULL, NULL);
        return;
    }

    int w = gdk_pixbuf_get_width(image);
    int h = gdk_pixbuf_get_height(image);
    double scale = MAX(1920.0 / w, 1080.0 / h);
    g_autoptr(GdkPixbuf) crop = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 1920, 1080);
    if (!crop) {
        g_task_return_pointer(task, NULL, NULL);
        return;
    }

    gdk_pixbuf_fill(crop, 0x000000ff);
    gdk_pixbuf_composite(image, crop, 0, 0, 1920, 1080,
                         (1920 - w * scale) / 2, (1080 - h * scale) / 2,
                         scale, scale, GDK_INTERP_BILINEAR, 255);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1920, 1080);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        g_task_return_pointer(task, NULL, NULL);
        return;
    }

    for (int y = 0; y < 1080; y++) {
        const guchar *src = gdk_pixbuf_get_pixels(crop) + y * gdk_pixbuf_get_rowstride(crop);
        uint32_t *dst = (uint32_t *)(cairo_image_surface_get_data(surface) + y * cairo_image_surface_get_stride(surface));
        for (int x = 0; x < 1920; x++, src += 3)
            dst[x] = (src[0] << 16) | (src[1] << 8) | src[2];
    }

    cairo_surface_mark_dirty(surface);
    g_task_return_pointer(task, surface, release_surface);
}

void
settings_update(shell_state *state)
{
    Preferences *prefs = state->preferences;
    if (g_atomic_int_compare_and_exchange(&prefs->dirty, TRUE, FALSE)) {
        if (prefs->app) {
            state->theme = g_settings_get_enum(prefs->app, "theme");
            state->system_accent = g_settings_get_boolean(prefs->app, "use-system-accent");
            state->system_wallpaper = g_settings_get_boolean(prefs->app, "show-wallpaper");
            state->hidden = g_settings_get_boolean(prefs->app, "hide-message-text");
            state->right_hand = g_settings_get_boolean(prefs->app, "right-hand-drive");
        }

        if (prefs->have_clock) {
            g_autofree char *format = g_settings_get_string(prefs->desktop, "clock-format");
            state->clock_12h = g_str_equal(format, "12h");
        }

        g_autofree char *scheme = prefs->desktop ? g_settings_get_string(prefs->desktop, "color-scheme") : NULL;
        state->light = state->theme == 1 || (!state->theme && scheme && !g_str_equal(scheme, "prefer-dark"));
        g_autofree char *accent = NULL;
        if (state->system_accent && prefs->have_accent)
            accent = g_settings_get_string(prefs->desktop, "accent-color");

        state->accent = accent_color(accent, state->light);

        g_autofree char *uri = NULL;
        if (state->system_wallpaper && prefs->background) {
            if (!state->light && prefs->have_dark)
                uri = g_settings_get_string(prefs->background, "picture-uri-dark");
            if (!uri || !*uri) {
                g_free(uri);
                uri = g_settings_get_string(prefs->background, "picture-uri");
            }
        }

        if (g_strcmp0(uri, prefs->uri)) {
            g_free(prefs->uri);
            prefs->uri = g_steal_pointer(&uri);
            g_clear_object(&prefs->task);
            g_clear_pointer(&state->wallpaper, cairo_surface_destroy);
            state->wallpaper_revision++;
            if (prefs->uri && *prefs->uri) {
                prefs->task = g_task_new(NULL, NULL, NULL, NULL);
                g_task_set_task_data(prefs->task, g_strdup(prefs->uri), g_free);
                g_task_run_in_thread(prefs->task, load_wallpaper);
            }
        }
    }

    if (prefs->task && g_task_get_completed(prefs->task)) {
        state->wallpaper = g_task_propagate_pointer(prefs->task, NULL);
        g_clear_object(&prefs->task);
        state->wallpaper_revision++;
    }
}

static char *
system_version(void)
{
    g_autofree char *version = NULL;
    if (g_file_get_contents("/usr/share/furios-branding/furios-version", &version, NULL, NULL) &&
        g_utf8_validate(version, -1, NULL) && *g_strstrip(version))
        return g_steal_pointer(&version);

    return g_get_os_info(G_OS_INFO_KEY_VERSION);
}

void
settings_init(shell_state *state)
{
    Preferences *prefs = g_new0(Preferences, 1);
    state->preferences = prefs;
    prefs->pretty_name = g_get_os_info(G_OS_INFO_KEY_PRETTY_NAME);
    prefs->version = system_version();
    state->system_wallpaper = TRUE;
    state->system_accent = TRUE;
    prefs->app = headunit_settings(NULL);
    if (!prefs->app)
        g_warning("Missing io.furios.headunit schema, settings will only apply to this session");

    prefs->desktop = open_settings("org.gnome.desktop.interface", "color-scheme",
                                   "accent-color", &prefs->have_accent);
    if (prefs->desktop) {
        g_autoptr(GSettingsSchema) schema = NULL;
        g_object_get(prefs->desktop, "settings-schema", &schema, NULL);
        prefs->have_clock = g_settings_schema_has_key(schema, "clock-format");
    }

    prefs->background = open_settings("org.gnome.desktop.background", "picture-uri",
                                      "picture-uri-dark", &prefs->have_dark);
    GSettings *sources[] = { prefs->app, prefs->desktop, prefs->background };
    for (guint i = 0; i < G_N_ELEMENTS(sources); i++) {
        if (sources[i])
            g_signal_connect(sources[i], "changed", G_CALLBACK(changed), prefs);
    }

    prefs->dirty = TRUE;
    settings_update(state);
}

void
settings_free(shell_state *state)
{
    Preferences *prefs = state->preferences;
    if (prefs->app) {
        g_settings_sync();
        g_clear_object(&prefs->app);
    }

    g_clear_object(&prefs->background);
    g_clear_object(&prefs->desktop);
    g_clear_object(&prefs->task);
    g_clear_pointer(&state->wallpaper, cairo_surface_destroy);
    g_free(prefs->uri);
    g_free(prefs->pretty_name);
    g_free(prefs->version);
    g_free(prefs);
}

#define SECTIONS \
    { 40, 144, 332, 78, "Appearance", ACTION_SECTION }, \
    { 40, 234, 332, 78, "Driving", ACTION_SECTION }, \
    { 40, 324, 332, 78, "About", ACTION_SECTION }

static const shell_button controls[] = {
    SECTIONS,
    { 452, 190, 246, 70, "System", ACTION_THEME },
    { 710, 190, 246, 70, "Light", ACTION_THEME },
    { 968, 190, 246, 70, "Dark", ACTION_THEME },
    { 440, 294, 786, 90, "Use system accent color", ACTION_ACCENT },
    { 440, 396, 786, 90, "Show wallpaper", ACTION_WALLPAPER },
    { 440, 498, 786, 90, "Hide message text", ACTION_PRIVACY }
};

static const shell_button driving[] = {
    SECTIONS,
    { 444, 174, 378, 326, "Left-hand drive", ACTION_DRIVING },
    { 842, 174, 378, 326, "Right-hand drive", ACTION_DRIVING }
};

static const shell_page sections[] = {
    PAGE_SETTINGS,
    PAGE_DRIVING,
    PAGE_ABOUT
};

int
settings_buttons(shell_page page, const shell_button **buttons)
{
    if (page == PAGE_DRIVING) {
        *buttons = driving;
        return G_N_ELEMENTS(driving);
    }

    *buttons = controls;
    if (page == PAGE_ABOUT)
        return G_N_ELEMENTS(sections);

    return G_N_ELEMENTS(controls);
}

void
settings_activate(shell_state *state, int index)
{
    GSettings *app = state->preferences->app;
    if (index < 3) {
        state->page = sections[index];
    } else if (state->page == PAGE_DRIVING) {
        state->right_hand = index == 4;
        if (app)
            g_settings_set_boolean(app, "right-hand-drive", state->right_hand);
    } else {
        switch (controls[index].action) {
        case ACTION_THEME:
            state->theme = index - 3;
            if (app)
                g_settings_set_enum(app, "theme", state->theme);
            break;
        case ACTION_ACCENT:
            state->system_accent = !state->system_accent;
            if (app)
                g_settings_set_boolean(app, "use-system-accent", state->system_accent);
            break;
        case ACTION_WALLPAPER:
            state->system_wallpaper = !state->system_wallpaper;
            if (app)
                g_settings_set_boolean(app, "show-wallpaper", state->system_wallpaper);
            break;
        case ACTION_PRIVACY:
            state->hidden = !state->hidden;
            if (app)
                g_settings_set_boolean(app, "hide-message-text", state->hidden);
            break;
        default:
            break;
        }
    }

    g_atomic_int_set(&state->preferences->dirty, TRUE);
}

static void
detail(cairo_t *cr, int y, const shell_state *state, const char *label, const char *value)
{
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    text(cr, 460, y, 23, dim, label, FALSE);
    text(cr, 808, y, 24, fg, value, TRUE);
}

void
draw_settings(cairo_t *cr, const shell_state *state)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->accent;

    rounded_rect(cr, 16, 16, 380, 608, 32, card);
    rounded_rect(cr, 412, 16, 852, 608, 32, card);

    if (state->page == PAGE_SETTINGS) {
        text(cr, 452, 88, 36, fg, "Appearance", TRUE);
        text(cr, 452, 154, 24, accent, "Theme", TRUE);
    } else if (state->page == PAGE_DRIVING) {
        text(cr, 452, 88, 36, fg, "Driving side", TRUE);
        text(cr, 452, 134, 23, dim, "Keep the map on the driver’s side.", FALSE);
        text(cr, 452, 562, 23, dim, state->right_hand ?
             "Music and notifications appear on the left." :
             "Music and notifications appear on the right.", FALSE);
    } else {
        char size[48];
        g_snprintf(size, sizeof size, "%d × %d", state->width, state->height);
        text(cr, 452, 88, 36, fg, "About", TRUE);
        const char *name = state->preferences->pretty_name;
        if (name && *name) {
            cairo_save(cr);
            cairo_rectangle(cr, 452, 124, 776, 100);
            cairo_clip(cr);
            text(cr, 452, 184, 34, accent, name, TRUE);
            cairo_restore(cr);
        }

        const char *version = state->preferences->version;
        detail(cr, 298, state, "Version", version && *version ? version : "Unknown");
        detail(cr, 366, state, "Build", HEADUNIT_VERSION);
        detail(cr, 434, state, "Connection", state->status);
        detail(cr, 502, state, "Resolution", size);
    }
}

void
draw_setting(cairo_t *cr, const shell_state *state, int index)
{
    int n = index - FIRST_ROW;
    const shell_button *b = get_button(state, index);
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned accent = state->accent;
    unsigned ink = state->light ? LIGHT_CARD : COLOR_BG;
    gboolean selected = n < 3 ? sections[n] == state->page :
                        b->action == ACTION_THEME ? state->theme == n - 3 :
                        b->action == ACTION_DRIVING ? state->right_hand == n - 3 : FALSE;
    int radius = b->h > 80 ? 24 : b->h / 2;
    int x = b->x, y = b->y, w = b->w, h = b->h;

    if (state->focus == index && !selected)
        rounded_rect(cr, x - 3, y - 3, w + 6, h + 6, radius + 3, accent);

    if (n < 3 || b->action == ACTION_THEME) {
        gboolean active = selected || state->pressed == index;
        rounded_rect(cr, x, y, w, h, radius, active ? accent : fill);
        if (n < 3) {
            text(cr, x + 28, y + 48, 25, active ? ink : fg, b->label, TRUE);
            text(cr, x + w - 46, y + 49, 31, active ? ink : dim, "›", TRUE);
        } else {
            center_text(cr, x + w / 2, y + h / 2, 24, active ? ink : fg, b->label);
        }

        return;
    }

    if (b->action == ACTION_DRIVING) {
        if (selected)
            rounded_rect(cr, x - 4, y - 4, w + 8, h + 8, 28, accent);

        rounded_rect(cr, x, y, w, h, 24, fill);
        int map = x + (n == 3 ? 24 : 142);
        int side = x + (n == 3 ? 248 : 24);
        rounded_rect(cr, map, y + 36, 212, 174, 18, accent);
        rounded_rect(cr, side, y + 36, 106, 94, 16, dim);
        rounded_rect(cr, side, y + 142, 106, 68, 16, dim);
        set_color(cr, ink);
        cairo_move_to(cr, map + 106, y + 88);
        cairo_line_to(cr, map + 136, y + 152);
        cairo_line_to(cr, map + 106, y + 139);
        cairo_line_to(cr, map + 76, y + 152);
        cairo_close_path(cr);
        cairo_fill(cr);
        center_text(cr, x + w / 2, y + 266, 26, selected ? accent : fg, b->label);
        return;
    }

    gboolean on = b->action == ACTION_ACCENT ? state->system_accent :
                  b->action == ACTION_WALLPAPER ? state->system_wallpaper : state->hidden;
    rounded_rect(cr, x, y, w, h, radius, fill);
    text(cr, x + 26, y + 54, 25, fg, b->label, TRUE);
    rounded_rect(cr, x + w - 108, y + 24, 82, 42, 21, on ? accent : dim);
    set_color(cr, ink);
    cairo_arc(cr, x + w - (on ? 48 : 86), y + 45, 15, 0, 2 * G_PI);
    cairo_fill(cr);
}
