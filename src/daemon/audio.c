/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "daemon/audio.h"

#include <glib.h>
#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>
#include <string.h>
#include <unistd.h>

/* 20 ms of 48 kHz, signed 16-bit stereo PCM */
#define PCM_PACKET_SIZE 3840
#define OP_TIMEOUT_MS 3000

typedef struct {
    uint32_t index;
    char *monitor;
} SinkInfo;

typedef struct {
    uint32_t sink;
    GArray *inputs;
} SinkInputs;

struct audio_capture {
    HeadunitContext *headunit;
    GThread *worker;
    GMainContext *main;
    gint stopping;
    pa_glib_mainloop *loop;
    pa_context *context;
    pa_stream *stream;
    uint32_t module;
    char *sink;
    char *previous;
    uint32_t sink_index;
    gboolean failed;
    gboolean congested;
    uint8_t packet[PCM_PACKET_SIZE];
    size_t buffered;
};

static gboolean
context_ready(const AudioCapture *audio)
{
    return audio->context && pa_context_get_state(audio->context) == PA_CONTEXT_READY;
}

static gboolean
timeout(gpointer data)
{
    *(gboolean *)data = TRUE;
    return G_SOURCE_REMOVE;
}

static GSource *
operation_timer(AudioCapture *audio, gboolean *expired)
{
    GSource *source = g_timeout_source_new(OP_TIMEOUT_MS);
    g_source_set_callback(source, timeout, expired, NULL);
    g_source_attach(source, audio->main);
    return source;
}

static void
timer_free(GSource *source)
{
    g_source_destroy(source);
    g_source_unref(source);
}

static gboolean
wait_context(AudioCapture *audio)
{
    gboolean expired = FALSE;
    GSource *timer = operation_timer(audio, &expired);

    while (!expired && !g_atomic_int_get(&audio->stopping) &&
           PA_CONTEXT_IS_GOOD(pa_context_get_state(audio->context)) && !context_ready(audio))
        g_main_context_iteration(audio->main, TRUE);

    timer_free(timer);
    return context_ready(audio);
}

static gboolean
wait_stream(AudioCapture *audio)
{
    gboolean expired = FALSE;
    GSource *timer = operation_timer(audio, &expired);

    while (!expired && !g_atomic_int_get(&audio->stopping) && context_ready(audio) &&
           PA_STREAM_IS_GOOD(pa_stream_get_state(audio->stream)) &&
           pa_stream_get_state(audio->stream) != PA_STREAM_READY)
        g_main_context_iteration(audio->main, TRUE);

    timer_free(timer);
    return pa_stream_get_state(audio->stream) == PA_STREAM_READY;
}

static gboolean
wait_operation(AudioCapture *audio, pa_operation *op)
{
    if (!op)
        return FALSE;

    gboolean expired = FALSE;
    GSource *timer = operation_timer(audio, &expired);
    while (!expired && context_ready(audio) && pa_operation_get_state(op) == PA_OPERATION_RUNNING)
        g_main_context_iteration(audio->main, TRUE);

    pa_operation_state_t state = pa_operation_get_state(op);
    if (state == PA_OPERATION_RUNNING)
        pa_operation_cancel(op);

    pa_operation_unref(op);
    timer_free(timer);
    return state == PA_OPERATION_DONE;
}

static void
on_success(pa_context *context, int success, void *data)
{
    (void)context;
    *(gboolean *)data = success != 0;
}

static void
on_module(pa_context *context, uint32_t index, void *data)
{
    (void)context;
    *(uint32_t *)data = index;
}

static void
on_server_info(pa_context *context, const pa_server_info *info, void *data)
{
    (void)context;
    if (info)
        *(char **)data = g_strdup(info->default_sink_name);
}

static char *
default_sink(AudioCapture *audio)
{
    char *name = NULL;
    if (!wait_operation(audio, pa_context_get_server_info(audio->context, on_server_info, &name)))
        g_clear_pointer(&name, g_free);

    return name;
}

static gboolean
set_default(AudioCapture *audio, const char *name)
{
    gboolean success = FALSE;
    return wait_operation(audio, pa_context_set_default_sink(audio->context, name, on_success, &success)) &&
           success;
}

static void
on_sink_info(pa_context *context, const pa_sink_info *info, int eol, void *data)
{
    (void)context;
    if (eol || !info)
        return;

    SinkInfo *sink = data;
    sink->index = info->index;
    g_free(sink->monitor);
    sink->monitor = g_strdup(info->monitor_source_name);
}

static SinkInfo
sink_info(AudioCapture *audio, const char *name)
{
    SinkInfo sink = {
        .index = PA_INVALID_INDEX
    };

    if (name && !wait_operation(audio, pa_context_get_sink_info_by_name(audio->context, name, on_sink_info, &sink))) {
        sink.index = PA_INVALID_INDEX;
        g_clear_pointer(&sink.monitor, g_free);
    }

    return sink;
}

static void
on_sink_input(pa_context *context, const pa_sink_input_info *info, int eol, void *data)
{
    (void)context;
    SinkInputs *inputs = data;
    if (!eol && info && info->sink == inputs->sink)
        g_array_append_val(inputs->inputs, info->index);
}

static void
move_inputs(AudioCapture *audio, uint32_t from, const char *to)
{
    if (from == PA_INVALID_INDEX || !to || !context_ready(audio))
        return;

    g_autoptr(GArray) list = g_array_new(FALSE, FALSE, sizeof(uint32_t));
    SinkInputs inputs = {
        .sink = from,
        .inputs = list
    };

    if (!wait_operation(audio, pa_context_get_sink_input_info_list(audio->context, on_sink_input, &inputs)))
        return;

    for (guint i = 0; i < list->len && context_ready(audio); i++) {
        uint32_t index = g_array_index(list, uint32_t, i);
        gboolean success = FALSE;
        if (!wait_operation(audio, pa_context_move_sink_input_by_name(audio->context, index, to, on_success, &success)) ||
            !success)
            g_debug("Could not move audio stream %u to %s", index, to);
    }
}

static void
consume_pcm(AudioCapture *audio, const uint8_t *data, size_t len)
{
    while (len && !audio->failed && !g_atomic_int_get(&audio->stopping)) {
        size_t n = MIN(len, sizeof audio->packet - audio->buffered);
        if (data) {
            memcpy(audio->packet + audio->buffered, data, n);
            data += n;
        } else {
            /* PulseAudio reports holes as NULL data with a nonzero length. */
            memset(audio->packet + audio->buffered, 0, n);
        }

        len -= n;
        audio->buffered += n;
        if (audio->buffered != sizeof audio->packet)
            continue;

        int rc = headunit_send_audio(audio->headunit, audio->packet, sizeof audio->packet);
        audio->buffered = 0;
        if (rc == HEADUNIT_ERR_AGAIN) {
            if (!audio->congested)
                g_debug("Car audio queue full, dropping PCM");
            audio->congested = TRUE;
        } else if (rc != HEADUNIT_OK) {
            if (rc != HEADUNIT_ERR_STATE)
                g_warning("Could not submit car audio: %d", rc);
            audio->failed = TRUE;
        } else {
            audio->congested = FALSE;
        }
    }
}

static void
on_read(pa_stream *stream, size_t length, void *data)
{
    (void)length;
    AudioCapture *audio = data;

    for (;;) {
        size_t available = pa_stream_readable_size(stream);
        if (available == 0)
            return;

        const void *pcm;
        size_t len;
        if (available == (size_t)-1 || pa_stream_peek(stream, &pcm, &len) < 0) {
            audio->failed = TRUE;
            return;
        }

        if (!len)
            return;

        consume_pcm(audio, pcm, len);
        if (pa_stream_drop(stream) < 0) {
            audio->failed = TRUE;
            return;
        }

        if (audio->failed || g_atomic_int_get(&audio->stopping))
            return;
    }
}

static gboolean
connect_audio(AudioCapture *audio)
{
    audio->loop = pa_glib_mainloop_new(audio->main);
    if (!audio->loop)
        return FALSE;

    audio->context = pa_context_new(pa_glib_mainloop_get_api(audio->loop), "Headunit Server");
    if (!audio->context || pa_context_connect(audio->context, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0)
        return FALSE;

    return wait_context(audio);
}

static gboolean
create_output(AudioCapture *audio)
{
    audio->previous = default_sink(audio);
    if (!audio->previous)
        return FALSE;

    g_autofree char *args = g_strdup_printf("sink_name=%s sink_properties=device.description=Headunit "
                                            "format=s16le rate=48000 channels=2 channel_map=front-left,front-right",
                                            audio->sink);
    return wait_operation(audio, pa_context_load_module(audio->context, "module-null-sink", args, on_module, &audio->module)) &&
           audio->module != PA_INVALID_INDEX;
}

static gboolean
connect_monitor(AudioCapture *audio, const char *monitor)
{
    const pa_sample_spec sample = {
        .format = PA_SAMPLE_S16LE,
        .rate = 48000,
        .channels = 2
    };

    pa_channel_map channels;
    pa_channel_map_init_stereo(&channels);
    const pa_buffer_attr attrs = {
        .maxlength = PCM_PACKET_SIZE * 8,
        .tlength = (uint32_t)-1,
        .prebuf = (uint32_t)-1,
        .minreq = (uint32_t)-1,
        .fragsize = PCM_PACKET_SIZE
    };

    audio->stream = pa_stream_new(audio->context, "Headunit playback", &sample, &channels);
    if (!audio->stream)
        return FALSE;

    pa_stream_set_read_callback(audio->stream, on_read, audio);
    if (pa_stream_connect_record(audio->stream, monitor, &attrs,
                                 PA_STREAM_ADJUST_LATENCY | PA_STREAM_DONT_MOVE) < 0)
        return FALSE;

    return wait_stream(audio);
}

static gboolean
route_audio(AudioCapture *audio)
{
    if (!create_output(audio) || g_atomic_int_get(&audio->stopping))
        return FALSE;

    SinkInfo car = sink_info(audio, audio->sink);
    audio->sink_index = car.index;
    g_autofree char *monitor = car.monitor;

    if (!monitor || !connect_monitor(audio, monitor) || g_atomic_int_get(&audio->stopping))
        return FALSE;

    SinkInfo previous = sink_info(audio, audio->previous);
    g_free(previous.monitor);

    if (!set_default(audio, audio->sink))
        return FALSE;

    move_inputs(audio, previous.index, audio->sink);
    return TRUE;
}

static void
restore_output(AudioCapture *audio)
{
    if (!context_ready(audio) || audio->module == PA_INVALID_INDEX)
        return;

    g_autofree char *current = default_sink(audio);
    const char *restore = current;
    if (g_strcmp0(current, audio->sink) == 0) {
        restore = audio->previous;
        if (restore && !set_default(audio, restore))
            g_warning("Could not restore default audio output to %s", restore);
    }

    if (restore && g_strcmp0(restore, audio->sink) != 0)
        move_inputs(audio, audio->sink_index, restore);

    gboolean success = FALSE;
    if (!wait_operation(audio, pa_context_unload_module(audio->context, audio->module, on_success, &success)) ||
        !success)
        g_warning("Could not remove Headunit audio output");
}

static gpointer
capture(gpointer data)
{
    AudioCapture *audio = data;

    if (connect_audio(audio) && !g_atomic_int_get(&audio->stopping) && route_audio(audio)) {
        g_message("Car audio ready: 48000 Hz stereo PCM");
        while (!audio->failed && !g_atomic_int_get(&audio->stopping) && context_ready(audio) &&
               pa_stream_get_state(audio->stream) == PA_STREAM_READY)
            g_main_context_iteration(audio->main, TRUE);

        if (!g_atomic_int_get(&audio->stopping) && headunit_get_state(audio->headunit) == HEADUNIT_STATE_ACTIVE)
            g_warning("Car audio capture stopped, restoring local playback");
    } else if (!g_atomic_int_get(&audio->stopping)) {
        g_warning("Could not route playback to the car, continuing without audio");
    }

    if (audio->stream) {
        pa_stream_set_read_callback(audio->stream, NULL, NULL);
        pa_stream_disconnect(audio->stream);
        pa_stream_unref(audio->stream);
    }

    restore_output(audio);
    if (audio->context) {
        pa_context_disconnect(audio->context);
        pa_context_unref(audio->context);
    }

    if (audio->loop)
        pa_glib_mainloop_free(audio->loop);

    return NULL;
}

AudioCapture *
audio_capture_new(HeadunitContext *context, const headunit_audio_config *config)
{
    if (!config || config->codec != HEADUNIT_AUDIO_PCM_S16 || config->sample_rate != 48000 || config->channels != 2) {
        g_warning("Unsupported car audio format");
        return NULL;
    }

    AudioCapture *audio = g_new0(AudioCapture, 1);
    audio->headunit = context;
    audio->module = PA_INVALID_INDEX;
    audio->sink_index = PA_INVALID_INDEX;
    audio->sink = g_strdup_printf("headunit_%ld", (long)getpid());
    audio->main = g_main_context_new();
    audio->worker = g_thread_new("car-audio", capture, audio);
    return audio;
}

void
audio_capture_free(AudioCapture *audio)
{
    if (!audio)
        return;

    g_atomic_int_set(&audio->stopping, TRUE);
    g_main_context_wakeup(audio->main);
    g_thread_join(audio->worker);
    g_main_context_unref(audio->main);
    g_free(audio->previous);
    g_free(audio->sink);
    g_free(audio);
}
