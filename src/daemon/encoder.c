/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "daemon/encoder.h"

#include <wels/codec_api.h>

struct encoder {
    ISVCEncoder *codec;
    gboolean initialized;
    int width;
    int height;
    uint8_t *yuv;
    gboolean valid;
    GByteArray *access_unit;
    gint64 start_us;
};

static int
red(uint32_t pixel)
{
    return (pixel >> 16) & 255;
}

static int
green(uint32_t pixel)
{
    return (pixel >> 8) & 255;
}

static int
blue(uint32_t pixel)
{
    return pixel & 255;
}

static uint8_t
luma(uint32_t pixel)
{
    return ((47 * red(pixel) + 157 * green(pixel) + 16 * blue(pixel) + 128) >> 8) + 16;
}

static void
convert_i420(Encoder *encoder, cairo_surface_t *surface, const cairo_rectangle_int_t *rect)
{
    int w = encoder->width;
    int h = encoder->height;
    int stride = cairo_image_surface_get_stride(surface);
    const uint8_t *pixels = cairo_image_surface_get_data(surface);
    uint8_t *y_plane = encoder->yuv;
    uint8_t *u_plane = y_plane + w * h;
    uint8_t *v_plane = u_plane + w * h / 4;

    int right = MIN(w, (rect->x + rect->width + 1) & ~1);
    int bottom = MIN(h, (rect->y + rect->height + 1) & ~1);

    for (int y = rect->y & ~1; y < bottom; y += 2) {
        const uint32_t *row0 = (const uint32_t *)(pixels + y * stride);
        const uint32_t *row1 = (const uint32_t *)(pixels + (y + 1) * stride);
        for (int x = rect->x & ~1; x < right; x += 2) {
            uint32_t a = row0[x];
            uint32_t b = row0[x + 1];
            uint32_t c = row1[x];
            uint32_t d = row1[x + 1];
            int r = (red(a) + red(b) + red(c) + red(d)) / 4;
            int g = (green(a) + green(b) + green(c) + green(d)) / 4;
            int b_avg = (blue(a) + blue(b) + blue(c) + blue(d)) / 4;
            int chroma = (y / 2) * (w / 2) + x / 2;

            y_plane[y * w + x] = luma(a);
            y_plane[y * w + x + 1] = luma(b);
            y_plane[(y + 1) * w + x] = luma(c);
            y_plane[(y + 1) * w + x + 1] = luma(d);
            u_plane[chroma] = ((-26 * r - 87 * g + 112 * b_avg + 128) >> 8) + 128;
            v_plane[chroma] = ((112 * r - 102 * g - 10 * b_avg + 128) >> 8) + 128;
        }
    }
}

Encoder *
encoder_new(int width, int height, int fps, int bitrate_kbps)
{
    if (width <= 0 || height <= 0 || width % 2 || height % 2 || fps <= 0)
        return NULL;

    Encoder *encoder = g_new0(Encoder, 1);
    encoder->width = width;
    encoder->height = height;
    encoder->yuv = g_malloc((size_t)width * height * 3 / 2);
    encoder->access_unit = g_byte_array_new();

    if (WelsCreateSVCEncoder(&encoder->codec) != 0 || !encoder->codec)
        goto fail;

    ISVCEncoder *codec = encoder->codec;
    SEncParamExt params = { 0 };
    if ((*codec)->GetDefaultParams(codec, &params) != cmResultSuccess)
        goto fail;

    params.iUsageType = CAMERA_VIDEO_REAL_TIME;
    params.iPicWidth = width;
    params.iPicHeight = height;
    params.iTargetBitrate = bitrate_kbps * 1000;
    params.iRCMode = RC_BITRATE_MODE;
    params.fMaxFrameRate = fps;
    params.iTemporalLayerNum = 1;
    params.iSpatialLayerNum = 1;
    params.uiIntraPeriod = fps;
    params.bEnableFrameSkip = false;
    params.iEntropyCodingModeFlag = 0;
    params.iComplexityMode = LOW_COMPLEXITY;
    params.iMultipleThreadIdc = 1;
    params.eSpsPpsIdStrategy = CONSTANT_ID;
    params.sSpatialLayers[0].iVideoWidth = width;
    params.sSpatialLayers[0].iVideoHeight = height;
    params.sSpatialLayers[0].fFrameRate = fps;
    params.sSpatialLayers[0].iSpatialBitrate = bitrate_kbps * 1000;
    params.sSpatialLayers[0].uiProfileIdc = PRO_BASELINE;
    params.sSpatialLayers[0].sSliceArgument.uiSliceMode = SM_SINGLE_SLICE;

    if ((*codec)->InitializeExt(codec, &params) != cmResultSuccess)
        goto fail;

    encoder->initialized = TRUE;
    int format = videoFormatI420;
    if ((*codec)->SetOption(codec, ENCODER_OPTION_DATAFORMAT, &format) != cmResultSuccess)
        goto fail;

    encoder->start_us = g_get_monotonic_time();
    g_message("encoder ready: %dx%d at %d fps, %d kbit/s", width, height, fps, bitrate_kbps);
    return encoder;

fail:
    g_warning("could not initialize OpenH264");
    encoder_free(encoder);
    return NULL;
}

void
encoder_free(Encoder *encoder)
{
    if (!encoder)
        return;

    if (encoder->codec) {
        if (encoder->initialized)
            (*encoder->codec)->Uninitialize(encoder->codec);
        WelsDestroySVCEncoder(encoder->codec);
    }

    g_byte_array_unref(encoder->access_unit);
    g_free(encoder->yuv);
    g_free(encoder);
}

static gboolean
append_layers(GByteArray *buffer, const SFrameBSInfo *info)
{
    if (info->iLayerNum < 0 || info->iLayerNum > MAX_LAYER_NUM_OF_FRAME)
        return FALSE;

    for (int i = 0; i < info->iLayerNum; i++) {
        const SLayerBSInfo *layer = &info->sLayerInfo[i];
        size_t total = 0;

        for (int n = 0; n < layer->iNalCount; n++) {
            int bytes = layer->pNalLengthInByte[n];
            if (bytes < 0 || (size_t)bytes > G_MAXUINT - total)
                return FALSE;
            total += bytes;
        }

        if (total > G_MAXUINT - buffer->len || (total && !layer->pBsBuf))
            return FALSE;

        if (total)
            g_byte_array_append(buffer, layer->pBsBuf, (guint)total);
    }
    return TRUE;
}

gboolean
encoder_encode(Encoder *encoder, cairo_surface_t *surface, const cairo_region_t *damage,
               gboolean keyframe,
               const uint8_t **data, size_t *len)
{
    ISVCEncoder *codec = encoder->codec;
    int w = encoder->width;
    int h = encoder->height;
    *data = NULL;
    *len = 0;
    g_byte_array_set_size(encoder->access_unit, 0);

    if (cairo_image_surface_get_width(surface) != w ||
        cairo_image_surface_get_height(surface) != h)
        return FALSE;

    cairo_surface_flush(surface);
    if (!encoder->valid || keyframe || !damage) {
        cairo_rectangle_int_t full = { 0, 0, w, h };
        convert_i420(encoder, surface, &full);
        encoder->valid = TRUE;
    } else {
        int count = cairo_region_num_rectangles(damage);
        for (int i = 0; i < count; i++) {
            cairo_rectangle_int_t rect;
            cairo_region_get_rectangle(damage, i, &rect);
            convert_i420(encoder, surface, &rect);
        }
    }

    if (keyframe && (*codec)->ForceIntraFrame(codec, true) != cmResultSuccess)
        return FALSE;

    SSourcePicture picture = {
        .iColorFormat = videoFormatI420,
        .iPicWidth = w,
        .iPicHeight = h,
        .iStride = { w, w / 2, w / 2 },
        .pData = { encoder->yuv, encoder->yuv + w * h,
                   encoder->yuv + w * h * 5 / 4 },
        .uiTimeStamp = (g_get_monotonic_time() - encoder->start_us) / 1000
    };

    SFrameBSInfo info = { 0 };

    if ((*codec)->EncodeFrame(codec, &picture, &info) != cmResultSuccess)
        return FALSE;
    if (info.eFrameType == videoFrameTypeSkip)
        return TRUE;
    if (!append_layers(encoder->access_unit, &info))
        return FALSE;

    *data = encoder->access_unit->data;
    *len = encoder->access_unit->len;
    return TRUE;
}
