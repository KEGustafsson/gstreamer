/*
 * Copyright (C) 2025 Fraunhofer Institute for Integrated Circuits IIS
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 51 Franklin St, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

/*
 * Please note that this GStreamer Software is licensed under the LGPL-2.1
 * but is combined with software that is licensed under different terms,
 * namely the “Software License for The Fraunhofer FDK MPEG-H Software”.
 * Fraunhofer as the initial licensor does not interpret the LGPL-2.1 as
 * requiring distribution of the MPEG-H Software under the LGPL-2.1 if
 * being distributed together with this GStreamer Software. Therefore,
 * downstream distribution of GStreamer Software does not imply any
 * right to redistribute the MPEG-H Software under the LGPL-2.1.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "gstmpeghdec.h"

#include <gst/pbutils/pbutils.h>
#include <string.h>

#define MAX_NUM_OUTPUT_CHANNELS 24
#define MAX_AUDIO_FRAME_SIZE 3072
#define MAX_OUTBUF_SIZE (MAX_NUM_OUTPUT_CHANNELS * MAX_AUDIO_FRAME_SIZE)
enum
{
  PROP_0,
  PROP_MPEGH_TARGET_LAYOUT,
  PROP_MPEGH_TARGET_REFERENCE_LEVEL,
  PROP_MPEGH_DRC_EFFECT_TYPE,
  PROP_MPEGH_DRC_ATTENUATION_FACTOR,
  PROP_MPEGH_DRC_BOOST_FACTOR,
  PROP_MPEGH_ALBUM_MODE
};

#define PROP_DEFAULT_MPEGH_TARGET_LAYOUT (6)
#define PROP_DEFAULT_MPEGH_TARGET_REFERENCE_LEVEL (-24.0)
#define PROP_DEFAULT_MPEGH_DRC_EFFECT_TYPE (GST_MPEGH_DRC_EFFECT_TYPE_GENERAL)
#define PROP_DEFAULT_MPEGH_DRC_ATTENUATION_FACTOR (1.0)
#define PROP_DEFAULT_MPEGH_DRC_BOOST_FACTOR (1.0)
#define PROP_DEFAULT_MPEGH_ALBUM_MODE (FALSE)

/* Notes on MPEG-D DRC
 *
 * Suggested Target Reference Level + Effect Types + default based on device classes:
 *  Mobile Device: -16 LKFS, [2, 3], default: 3
 *  TV: -24 LKFS, [-1, 1, 2, 6], default: 6
 *  AVR: -31 LKFS. [-1, 1, 2, 6], default: 6
 */
static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE ("sink",
    GST_PAD_SINK,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS ("audio/x-mpeg-h, "
        "stream-format = (string) { mhas, raw }, "
        "framed = (boolean) true, "
        "stream-type = (string) single, "
        "profile = (string) baseline, "
        "level = (int) { 1, 2, 3, 4 }, " "rate = (int)48000")
    );

static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE ("src",
    GST_PAD_SRC,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS ("audio/x-raw, "
        "format=(string) " GST_AUDIO_NE (S32) ", "
        "layout=(string) interleaved, "
        "channels = (int) [ 1, 24 ], " "rate = (int) 48000")
    );

GST_DEBUG_CATEGORY_STATIC (gst_mpeghdec_debug);
#define GST_CAT_DEFAULT gst_mpeghdec_debug

static void gst_mpeghdec_set_property (GObject * object, guint prop_id,
    const GValue * value, GParamSpec * pspec);
static void gst_mpeghdec_get_property (GObject * object, guint prop_id,
    GValue * value, GParamSpec * pspec);

static gboolean gst_mpeghdec_start (GstAudioDecoder * dec);
static gboolean gst_mpeghdec_stop (GstAudioDecoder * dec);
static gboolean gst_mpeghdec_set_format (GstAudioDecoder * dec, GstCaps * caps);
static GstFlowReturn gst_mpeghdec_handle_frame (GstAudioDecoder * dec,
    GstBuffer * inbuf);
static void gst_mpeghdec_flush (GstAudioDecoder * dec, gboolean hard);

G_DEFINE_TYPE (GstMpeghDec, gst_mpeghdec, GST_TYPE_AUDIO_DECODER);

#define GST_MPEGH_EFFECT_TYPE (gst_mpegh_effect_type_get_type())
static GType
gst_mpegh_effect_type_get_type (void)
{
  static GType mpegh_drc_effect_type = 0;
  static const GEnumValue drc_effect_types[] = {
    {GST_MPEGH_DRC_EFFECT_TYPE_OFF, "Off", "off"},
    {GST_MPEGH_DRC_EFFECT_TYPE_NONE, "None", "none"},
    {GST_MPEGH_DRC_EFFECT_TYPE_NIGHT, "Late night", "night"},
    {GST_MPEGH_DRC_EFFECT_TYPE_NOISY, "Noisy environment", "noisy"},
    {GST_MPEGH_DRC_EFFECT_TYPE_LIMITED, "Limited playback range", "limited"},
    {GST_MPEGH_DRC_EFFECT_TYPE_LOWLEVEL, "Low playback level", "lowlevel"},
    {GST_MPEGH_DRC_EFFECT_TYPE_DIALOG, "Dialog enhancement", "dialog"},
    {GST_MPEGH_DRC_EFFECT_TYPE_GENERAL, "General compression", "general"},
    {0, NULL, NULL}
  };

  if (!mpegh_drc_effect_type) {
    mpegh_drc_effect_type =
        g_enum_register_static ("GstMpeghEffectType", drc_effect_types);
  }
  return mpegh_drc_effect_type;
}

static void
gst_mpeghdec_set_property (GObject * object, guint prop_id,
    const GValue * value, GParamSpec * pspec)
{
  GST_AUDIO_DECODER_STREAM_LOCK (object);
  GstMpeghDec *self = GST_MPEGHDEC (object);
  MPEGH_DECODER_ERROR err;
  GST_DEBUG_OBJECT (self, "set_property: property_id = %d", prop_id);
  switch (prop_id) {
    case PROP_MPEGH_TARGET_LAYOUT:
      self->targetLayout = g_value_get_int (value);
      break;
    case PROP_MPEGH_TARGET_REFERENCE_LEVEL:
      self->targetReferenceLevel = g_value_get_float (value);
      /* If decoder is already initialized, also set on API directly to switch during runtime */
      if (self->dec) {
        /* Note: mpeghdec API needs the loudness value mapped to an int [40...127] */
        gint loudness = self->targetReferenceLevel * -4;
        err =
            mpeghdecoder_setParam (self->dec,
            MPEGH_DEC_PARAM_TARGET_REFERENCE_LEVEL, loudness);
        if (err != MPEGH_DEC_OK) {
          GST_ERROR_OBJECT (self,
              "Failed to set drc reference level %d with error: %d", loudness,
              err);
        }
      }
      break;
    case PROP_MPEGH_DRC_EFFECT_TYPE:
      self->drcEffectType = g_value_get_enum (value);
      /* If decoder is already initialized, also set on API directly to switch during runtime */
      if (self->dec) {
        err =
            mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_EFFECT_TYPE,
            self->drcEffectType);
        if (err != MPEGH_DEC_OK) {
          GST_ERROR_OBJECT (self,
              "Failed to set drc effect type %d with error: %d",
              self->drcEffectType, err);
        }
      }
      break;
    case PROP_MPEGH_DRC_ATTENUATION_FACTOR:
      self->drcAttenuationFactor = g_value_get_float (value);
      /* If decoder is already initialized, also set on API directly to switch during runtime */
      if (self->dec) {
        /* Note: FDK API needs the attenuation factor mapped to an int [0...127] */
        gint attenuation = self->drcAttenuationFactor * 127;
        err =
            mpeghdecoder_setParam (self->dec,
            MPEGH_DEC_PARAM_ATTENUATION_FACTOR, attenuation);
        if (err != MPEGH_DEC_OK) {
          GST_ERROR_OBJECT (self,
              "Failed to set drc attenuation factor %d with error: %d",
              attenuation, err);
        }
      }
      break;
    case PROP_MPEGH_DRC_BOOST_FACTOR:
      self->drcBoostFactor = g_value_get_float (value);
      /* If decoder is already initialized, also set on API directly to switch during runtime */
      if (self->dec) {
        /* Note: FDK API needs the boost factor mapped to an int [0...127] */
        gint boost = self->drcBoostFactor * 127;
        err =
            mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_BOOST_FACTOR,
            boost);
        if (err != MPEGH_DEC_OK) {
          GST_ERROR_OBJECT (self,
              "Failed to set drc boost factor %d with error: %d", boost, err);
        }
      }
      break;
    case PROP_MPEGH_ALBUM_MODE:
      self->albumMode = g_value_get_boolean (value);
      /* If decoder is already initialized, also set on API directly to switch during runtime */
      if (self->dec) {
        gint albumMode = self->albumMode ? 1 : 0;
        err =
            mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_ALBUM_MODE,
            albumMode);
        if (err != MPEGH_DEC_OK) {
          GST_ERROR_OBJECT (self,
              "Failed to set drc album mode %d with error: %d", albumMode, err);
        }
      }
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
  GST_AUDIO_DECODER_STREAM_UNLOCK (object);
}

static void
gst_mpeghdec_get_property (GObject * object, guint prop_id, GValue * value,
    GParamSpec * pspec)
{
  GST_AUDIO_DECODER_STREAM_LOCK (object);
  GstMpeghDec *self = GST_MPEGHDEC (object);
  GST_DEBUG_OBJECT (self, "get_property: property_id = %d", prop_id);
  switch (prop_id) {
    case PROP_MPEGH_TARGET_LAYOUT:
      g_value_set_int (value, self->targetLayout);
      break;
    case PROP_MPEGH_TARGET_REFERENCE_LEVEL:
      g_value_set_float (value, self->targetReferenceLevel);
      break;
    case PROP_MPEGH_DRC_EFFECT_TYPE:
      g_value_set_enum (value, self->drcEffectType);
      break;
    case PROP_MPEGH_DRC_ATTENUATION_FACTOR:
      g_value_set_float (value, self->drcAttenuationFactor);
      break;
    case PROP_MPEGH_DRC_BOOST_FACTOR:
      g_value_set_float (value, self->drcBoostFactor);
      break;
    case PROP_MPEGH_ALBUM_MODE:
      g_value_set_boolean (value, self->albumMode);
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
  GST_AUDIO_DECODER_STREAM_UNLOCK (object);
}

static gboolean
gst_mpeghdec_start (GstAudioDecoder * dec)
{
  GST_AUDIO_DECODER_STREAM_LOCK (dec);
  GstMpeghDec *self = GST_MPEGHDEC (dec);
  GST_DEBUG_OBJECT (self, "start");

  self->sampleRate = 0;
  self->channels = 0;
  GST_AUDIO_DECODER_STREAM_UNLOCK (dec);
  return TRUE;
}

static gboolean
gst_mpeghdec_stop (GstAudioDecoder * dec)
{
  GST_AUDIO_DECODER_STREAM_LOCK (dec);
  GstMpeghDec *self = GST_MPEGHDEC (dec);
  GST_DEBUG_OBJECT (self, "stop");

  g_free (self->decode_buffer);
  self->decode_buffer = NULL;

  if (self->dec)
    mpeghdecoder_destroy (self->dec);
  self->dec = NULL;
  GST_AUDIO_DECODER_STREAM_UNLOCK (dec);
  return TRUE;
}

static gboolean
gst_mpeghdec_set_format (GstAudioDecoder * dec, GstCaps * caps)
{
  GST_AUDIO_DECODER_STREAM_LOCK (dec);
  GstMpeghDec *self = GST_MPEGHDEC (dec);
  GST_DEBUG_OBJECT (self, "set_format");

  gboolean ret = TRUE;
  gboolean isRaw = FALSE;
  GstStructure *s;
  MPEGH_DECODER_ERROR err;

  if (self->dec) {
    /* drain */
    gst_mpeghdec_handle_frame (dec, NULL);
    mpeghdecoder_destroy (self->dec);
    self->dec = NULL;
  }

  s = gst_caps_get_structure (caps, 0);
  const gchar *streamFormat = gst_structure_get_string (s, "stream-format");
  if (strcmp (streamFormat, "raw") == 0) {
    isRaw = TRUE;
  } else if (strcmp (streamFormat, "mhas") == 0) {
    isRaw = FALSE;
  } else {
    g_assert_not_reached ();
  }

  self->dec = mpeghdecoder_init (self->targetLayout);
  if (!self->dec) {
    GST_ERROR_OBJECT (self,
        "mpeghdecoder_init FAILED! Maybe unsupported target layout(%d)",
        self->targetLayout);
    ret = FALSE;
    goto out;
  }

  if (isRaw) {
    GstBuffer *codec_data = NULL;
    GstMapInfo map;
    guint8 *data;
    guint size;
    gst_structure_get (s, "codec_data", GST_TYPE_BUFFER, &codec_data, NULL);
    if (!codec_data) {
      GST_ERROR_OBJECT (self, "MHA1 without codec_data not supported");
      ret = FALSE;
      goto out;
    }

    gst_buffer_map (codec_data, &map, GST_MAP_READ);
    data = map.data;
    size = map.size;
    err = mpeghdecoder_setMhaConfig (self->dec, data, size);
    if (err != MPEGH_DEC_OK) {
      gst_buffer_unmap (codec_data, &map);
      gst_buffer_unref (codec_data);
      GST_ERROR_OBJECT (self, "Invalid codec_data: %d", err);
      ret = FALSE;
      goto out;
    }
    gst_buffer_unmap (codec_data, &map);
    gst_buffer_unref (codec_data);
  }

  if (!self->decode_buffer) {
    self->decode_buffer = g_new (gint32, MAX_OUTBUF_SIZE);
  }

  /* Configure default target reference level parameter. */
  /* Note: FDK API needs the loudness value mapped to a int [40...127] */
  gint loudness = self->targetReferenceLevel * -4;
  err =
      mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_TARGET_REFERENCE_LEVEL,
      loudness);
  if (err != MPEGH_DEC_OK) {
    GST_ERROR_OBJECT (self,
        "Failed to set drc reference level %d with error: %d", loudness, err);
    ret = FALSE;
    goto out;
  }

  /* Configure default drc target effect type parameter (only applied for xHE-AAC) */
  err =
      mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_EFFECT_TYPE,
      self->drcEffectType);
  if (err != MPEGH_DEC_OK) {
    GST_ERROR_OBJECT (self, "Failed to set drc effect type %d with error: %d",
        self->drcEffectType, err);
    ret = FALSE;
    goto out;
  }

  /* Configure default drc attenuation factor */
  /* Note: FDK API needs the attenuation factor mapped to an int [0...127] */
  gint attenuation = self->drcAttenuationFactor * 127;
  err =
      mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_ATTENUATION_FACTOR,
      attenuation);
  if (err != MPEGH_DEC_OK) {
    GST_ERROR_OBJECT (self,
        "Failed to set drc attenuation factor %d with error: %d", attenuation,
        err);
    ret = FALSE;
    goto out;
  }

  /* Configure default drc boost factor */
  /* Note: FDK API needs the boost factor mapped to an int [0...127] */
  gint boost = self->drcBoostFactor * 127;
  err = mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_BOOST_FACTOR, boost);
  if (err != MPEGH_DEC_OK) {
    GST_ERROR_OBJECT (self, "Failed to set drc boost factor %d with error: %d",
        boost, err);
    ret = FALSE;
    goto out;
  }

  /* Configure default album mode */
  gint albumMode = self->albumMode ? 1 : 0;
  err =
      mpeghdecoder_setParam (self->dec, MPEGH_DEC_PARAM_ALBUM_MODE, albumMode);
  if (err != MPEGH_DEC_OK) {
    GST_ERROR_OBJECT (self, "Failed to set drc album mode %d with error: %d",
        albumMode, err);
    ret = FALSE;
    goto out;
  }

out:
  GST_AUDIO_DECODER_STREAM_UNLOCK (dec);
  return ret;
}

static gboolean
gst_mpeghdec_map_channels (GstMpeghDec * self)
{
  switch (self->targetLayout) {
    case 1:
      if (self->channels != 1) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      break;
    case 2:
      if (self->channels != 2) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      break;
    case 3:
      if (self->channels != 3) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      break;
    case 4:
      if (self->channels != 4) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_REAR_CENTER;
      break;
    case 5:
      if (self->channels != 5) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      break;
    case 6:
      if (self->channels != 6) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      break;
    case 7:
      if (self->channels != 8) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_WIDE_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_WIDE_RIGHT;
      break;
    case 8:
    default:
      return FALSE;
    case 9:
      if (self->channels != 3) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_REAR_CENTER;
      break;
    case 10:
      if (self->channels != 4) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      break;
    case 11:
      if (self->channels != 7) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_REAR_CENTER;
      break;
    case 12:
      if (self->channels != 8) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_SIDE_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_SIDE_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      break;
    case 13:
      if (self->channels != 24) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_WIDE_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_WIDE_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[8] = GST_AUDIO_CHANNEL_POSITION_REAR_CENTER;
      self->positions[9] = GST_AUDIO_CHANNEL_POSITION_LFE2;
      self->positions[10] = GST_AUDIO_CHANNEL_POSITION_SIDE_LEFT;
      self->positions[11] = GST_AUDIO_CHANNEL_POSITION_SIDE_RIGHT;
      self->positions[12] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[13] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      self->positions[14] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_CENTER;
      self->positions[15] = GST_AUDIO_CHANNEL_POSITION_TOP_CENTER;
      self->positions[16] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_LEFT;
      self->positions[17] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_RIGHT;
      self->positions[18] = GST_AUDIO_CHANNEL_POSITION_TOP_SIDE_LEFT;
      self->positions[19] = GST_AUDIO_CHANNEL_POSITION_TOP_SIDE_RIGHT;
      self->positions[20] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_CENTER;
      self->positions[21] = GST_AUDIO_CHANNEL_POSITION_BOTTOM_FRONT_CENTER;
      self->positions[22] = GST_AUDIO_CHANNEL_POSITION_BOTTOM_FRONT_LEFT;
      self->positions[23] = GST_AUDIO_CHANNEL_POSITION_BOTTOM_FRONT_RIGHT;
      break;
    case 14:
      if (self->channels != 8) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      break;
    case 15:
      if (self->channels != 12) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_LFE2;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_SIDE_LEFT;
      self->positions[8] = GST_AUDIO_CHANNEL_POSITION_SIDE_RIGHT;
      self->positions[9] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[10] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      self->positions[11] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_CENTER;
      break;
    case 16:
      if (self->channels != 10) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      self->positions[8] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_LEFT;
      self->positions[9] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_RIGHT;
      break;
    case 17:
      if (self->channels != 12) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      self->positions[8] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_CENTER;
      self->positions[9] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_LEFT;
      self->positions[10] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_RIGHT;
      self->positions[11] = GST_AUDIO_CHANNEL_POSITION_TOP_CENTER;
      break;
    case 18:
      if (self->channels != 14) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_SIDE_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_SIDE_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[8] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[9] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      self->positions[10] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_CENTER;
      self->positions[11] = GST_AUDIO_CHANNEL_POSITION_TOP_SIDE_LEFT;
      self->positions[12] = GST_AUDIO_CHANNEL_POSITION_TOP_SIDE_RIGHT;
      self->positions[13] = GST_AUDIO_CHANNEL_POSITION_TOP_CENTER;
      break;
    case 19:
      if (self->channels != 12) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_SIDE_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_SIDE_RIGHT;
      self->positions[8] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[9] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      self->positions[10] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_LEFT;
      self->positions[11] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_RIGHT;
      break;
    case 20:
      if (self->channels != 14) {
        return FALSE;
      }
      self->positions[0] = GST_AUDIO_CHANNEL_POSITION_FRONT_LEFT;
      self->positions[1] = GST_AUDIO_CHANNEL_POSITION_FRONT_RIGHT;
      self->positions[2] = GST_AUDIO_CHANNEL_POSITION_FRONT_CENTER;
      self->positions[3] = GST_AUDIO_CHANNEL_POSITION_LFE1;
      self->positions[4] = GST_AUDIO_CHANNEL_POSITION_REAR_LEFT;
      self->positions[5] = GST_AUDIO_CHANNEL_POSITION_REAR_RIGHT;
      self->positions[6] = GST_AUDIO_CHANNEL_POSITION_SIDE_LEFT;
      self->positions[7] = GST_AUDIO_CHANNEL_POSITION_SIDE_RIGHT;
      self->positions[8] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_LEFT;
      self->positions[9] = GST_AUDIO_CHANNEL_POSITION_TOP_FRONT_RIGHT;
      self->positions[10] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_LEFT;
      self->positions[11] = GST_AUDIO_CHANNEL_POSITION_TOP_REAR_RIGHT;
      self->positions[12] = GST_AUDIO_CHANNEL_POSITION_WIDE_LEFT;
      self->positions[13] = GST_AUDIO_CHANNEL_POSITION_WIDE_RIGHT;
      break;
  }
  return TRUE;
}

static GstFlowReturn
gst_mpeghdec_handle_frame (GstAudioDecoder * dec, GstBuffer * inbuf)
{
  GST_AUDIO_DECODER_STREAM_LOCK (dec);
  GstMpeghDec *self = GST_MPEGHDEC (dec);
  GST_DEBUG_OBJECT (self, "handle_frame");
  GstFlowReturn ret = GST_FLOW_OK;
  GstBuffer *outbuf;
  GstMapInfo imap;
  MPEGH_DECODER_ERROR err;
  MPEGH_DECODER_OUTPUT_INFO outInfo;

  if (inbuf) {
    gst_buffer_map (inbuf, &imap, GST_MAP_READ);

    /* feed decoder with data */
    int64_t in_pts = 0;
    GST_DEBUG_OBJECT (self, "input buffer = %" GST_PTR_FORMAT, (void *) inbuf);
    if (GST_BUFFER_PTS_IS_VALID (inbuf)) {
      in_pts = GST_BUFFER_PTS (inbuf);
    } else {
      GST_WARNING_OBJECT (inbuf, ": input buffer NO VALID PTS attached!");
    }

    GST_DEBUG_OBJECT (self, "in_pts %" GST_TIME_FORMAT, GST_TIME_ARGS (in_pts));
    err = mpeghdecoder_process (self->dec, imap.data, imap.size, in_pts);
    if (err != MPEGH_DEC_OK) {
      GST_ERROR_OBJECT (self, "mpeghdecoder_process failed with %d", err);
      goto out;
    }
  } else {
    GST_DEBUG_OBJECT (self, "input buffer is NULL; assuming EOS!");
    err = mpeghdecoder_flushAndGet (self->dec);
    if (err != MPEGH_DEC_OK) {
      GST_ERROR_OBJECT (self, "mpeghdecoder_flushAndGet failed with %d", err);
      goto out;
    }
  }

  while (err == MPEGH_DEC_OK) {
    int outNumSamplesCh;
    int outNumchannels;
    int outSampleRate;
    err =
        mpeghdecoder_getSamples (self->dec, self->decode_buffer,
        MAX_OUTBUF_SIZE, &outInfo);
    if (err != MPEGH_DEC_OK && err != MPEGH_DEC_FEED_DATA) {
      GST_ERROR_OBJECT (self, "mpeghdecoder_getSamples failed with %d", err);
      goto out;
    } else {
      outNumSamplesCh = outInfo.numSamplesPerChannel;
      outSampleRate = outInfo.sampleRate;
      outNumchannels = outInfo.numChannels;
      if (err == MPEGH_DEC_FEED_DATA) {
        continue;
      }
    }

    GST_DEBUG_OBJECT (self, "outNumSamplesCh = %d", outNumSamplesCh);
    if (self->channels != outNumchannels || self->sampleRate != outSampleRate) {
      self->channels = outNumchannels;
      self->sampleRate = outSampleRate;

      if (!gst_mpeghdec_map_channels (self)) {
        GST_ERROR_OBJECT (self, "Failed to get channel positions");
        ret = GST_FLOW_NOT_NEGOTIATED;
        goto out;
      }

      gst_audio_info_set_format (&self->info, GST_AUDIO_FORMAT_S32,
          self->sampleRate, self->channels, self->positions);
      if (!gst_audio_decoder_set_output_format (dec, &self->info)) {
        GST_ERROR_OBJECT (self, "Failed to set output format");
        ret = GST_FLOW_NOT_NEGOTIATED;
        goto out;
      }
    }

    outbuf =
        gst_audio_decoder_allocate_output_buffer (dec,
        outNumSamplesCh * GST_AUDIO_INFO_BPF (&self->info));

    GST_DEBUG_OBJECT (self, "gst_buffer_get_size = %lu",
        gst_buffer_get_size (outbuf));
    gst_buffer_fill (outbuf, 0, self->decode_buffer,
        gst_buffer_get_size (outbuf));
    GST_DEBUG_OBJECT (self, "output buffer = %" GST_PTR_FORMAT,
        (void *) outbuf);

    ret = gst_audio_decoder_finish_frame (dec, outbuf, 1);
  }

out:
  if (inbuf) {
    gst_buffer_unmap (inbuf, &imap);
  }
  GST_AUDIO_DECODER_STREAM_UNLOCK (dec);
  return ret;
}

static void
gst_mpeghdec_flush (GstAudioDecoder * dec, gboolean hard)
{
  GST_AUDIO_DECODER_STREAM_LOCK (dec);
  GstMpeghDec *self = GST_MPEGHDEC (dec);
  GST_DEBUG_OBJECT (self, "flush");
  if (self->dec) {
    MPEGH_DECODER_ERROR err;
    err = mpeghdecoder_flush (self->dec);
    if (err != MPEGH_DEC_OK) {
      GST_ERROR_OBJECT (self, "flushing error: %d", err);
    }
  }
  GST_AUDIO_DECODER_STREAM_UNLOCK (dec);
}

static void
gst_mpeghdec_init (GstMpeghDec * self)
{
  GST_DEBUG_OBJECT (self, "init");
  self->dec = NULL;
  self->targetLayout = PROP_DEFAULT_MPEGH_TARGET_LAYOUT;
  self->targetReferenceLevel = PROP_DEFAULT_MPEGH_TARGET_REFERENCE_LEVEL;
  self->drcEffectType = PROP_DEFAULT_MPEGH_DRC_EFFECT_TYPE;
  self->drcAttenuationFactor = PROP_DEFAULT_MPEGH_DRC_ATTENUATION_FACTOR;
  self->drcBoostFactor = PROP_DEFAULT_MPEGH_DRC_BOOST_FACTOR;
  self->albumMode = PROP_DEFAULT_MPEGH_ALBUM_MODE;

  gst_audio_decoder_set_drainable (GST_AUDIO_DECODER (self), TRUE);
  gst_audio_decoder_set_needs_format (GST_AUDIO_DECODER (self), TRUE);
}

static void
gst_mpeghdec_class_init (GstMpeghDecClass * klass)
{
  GstElementClass *element_class = GST_ELEMENT_CLASS (klass);
  GstAudioDecoderClass *base_class = GST_AUDIO_DECODER_CLASS (klass);
  GObjectClass *gobject_class = (GObjectClass *) klass;

  base_class->start = GST_DEBUG_FUNCPTR (gst_mpeghdec_start);
  base_class->stop = GST_DEBUG_FUNCPTR (gst_mpeghdec_stop);
  base_class->set_format = GST_DEBUG_FUNCPTR (gst_mpeghdec_set_format);
  base_class->handle_frame = GST_DEBUG_FUNCPTR (gst_mpeghdec_handle_frame);
  base_class->flush = GST_DEBUG_FUNCPTR (gst_mpeghdec_flush);

  gobject_class->set_property = GST_DEBUG_FUNCPTR (gst_mpeghdec_set_property);
  gobject_class->get_property = GST_DEBUG_FUNCPTR (gst_mpeghdec_get_property);

  gst_element_class_add_static_pad_template (element_class, &sink_template);
  gst_element_class_add_static_pad_template (element_class, &src_template);

  gst_element_class_set_static_metadata (element_class, "MPEG-H audio decoder",
      "Codec/Decoder/Audio", "MPEG-H audio decoder",
      "<mpeg-h-techsupport@iis.fraunhofer.de>");

  g_object_class_install_property (gobject_class, PROP_MPEGH_TARGET_LAYOUT,
      g_param_spec_int ("target-layout", "Target Layout",
          "Target Layout (can only be set at initialization)", 1, 20,
          PROP_DEFAULT_MPEGH_TARGET_LAYOUT,
          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class,
      PROP_MPEGH_TARGET_REFERENCE_LEVEL, g_param_spec_float ("target-ref-level",
          "Target Reference Level", "Desired Target Reference Level", -31.75,
          -10.0, PROP_DEFAULT_MPEGH_TARGET_REFERENCE_LEVEL,
          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_MPEGH_DRC_EFFECT_TYPE,
      g_param_spec_enum ("drc-effect-type", "MPEG-D DRC Effect Type",
          "Desired MPEG-D DRC Effect Type", GST_MPEGH_EFFECT_TYPE,
          PROP_DEFAULT_MPEGH_DRC_EFFECT_TYPE,
          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class,
      PROP_MPEGH_DRC_ATTENUATION_FACTOR, g_param_spec_float ("drc-cut-level",
          "DRC Attenuation Factor",
          "Attenuation scaling factor applied to attenuation DRC gains", 0.0,
          1.0, PROP_DEFAULT_MPEGH_DRC_ATTENUATION_FACTOR,
          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_MPEGH_DRC_BOOST_FACTOR,
      g_param_spec_float ("drc-boost-level", "DRC Boost Factor",
          "Boost scaling factor applied to amplification DRC gains", 0.0, 1.0,
          PROP_DEFAULT_MPEGH_DRC_BOOST_FACTOR,
          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  g_object_class_install_property (gobject_class, PROP_MPEGH_ALBUM_MODE,
      g_param_spec_boolean ("album-mode", "Album Mode",
          "Enable/Disable album mode", PROP_DEFAULT_MPEGH_ALBUM_MODE,
          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));

  /* Register new types */
  gst_type_mark_as_plugin_api (GST_MPEGH_EFFECT_TYPE, 0);
}

static gboolean
plugin_init (GstPlugin * plugin)
{
  GST_DEBUG_CATEGORY_INIT (gst_mpeghdec_debug, "mpeghdec", 0, "MPEG-H Decoder");
  return gst_element_register (plugin, "mpeghdec", GST_RANK_PRIMARY,
      GST_TYPE_MPEGHDEC);
}

GST_PLUGIN_DEFINE (GST_VERSION_MAJOR, GST_VERSION_MINOR, mpeghdec,
    "MPEG-H Decoder", plugin_init, VERSION, "LGPL", "Fraunhofer",
    "http://www.iis.fraunhofer.de/")
