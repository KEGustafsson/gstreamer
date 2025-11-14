/* GStreamer
 *
 * Copyright (c) 2025 Centricular Ltd
 *  @author: Taruntej Kanakamalla <tarun@centricular.com>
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

/**
 * SECTION:element-eflvmux
 * @title: eflvmux
 * @see_also: #GstFlvMux
 *
 * `eflvmux` is an extension to the `flvmux`, capable of multiplexing multiple tracks and signalling
 * advanced codecs in FOURCC format as per Enhanced RTMP (V2) specification.
 *
 * Note:
 * The `audio` pad will stream the data in legacy FLV format by default.It will stream the data in Extended FLV format
 * if the pad property `enhanced` is set to TRUE. The `audio_%u` will only stream in the Extended FLV format.
 * So it is important to specify the corresponding pad template while linking pads using `gst_element_link_pads` or `_parse_launch`.
 * Failing to specify the pad template can result in sending the data in the wrong FLV format.
 *
 * ## Example launch line streaming 2 audio tracks to Twitch
 *
 * ``` bash
 * gst-launch-1.0 videotestsrc pattern=ball ! 'video/x-raw,format=I420,width=1280,height=720,framerate=30/1' ! \
 *    timeoverlay ! videoconvert ! x264enc tune=zerolatency key-int-max=30 ! h264parse ! eflvmux name=mux ! \
 *    rtmp2sink location="rtmp://ingest.global-contribute.live-video.net/app/$STREAM_KEY" \
 *    audiotestsrc wave=ticks ! fdkaacenc ! mux.audio \
 *    audiotestsrc !  fdkaacenc ! mux.audio_1
 * ```
 *
 * Note that the VOD track needs to be in enhanced FLV format and the track index has to be a non-zero value for the Twitch to accept it.
 *
 * Since: 1.28
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "gstflvelements.h"
#include "gsteflvmux.h"
#include "flvdefs.h"
enum
{
  PROP_PAD_0,
  PROP_PAD_ENHANCED
};

#define DEFAULT_PAD_ENHANCED (FALSE)

#define gst_eflv_mux_parent_class parent_class

GST_DEBUG_CATEGORY_STATIC (eflvmux_debug);
#define GST_CAT_DEFAULT eflvmux_debug

G_DEFINE_TYPE (GstEFlvMuxPad, gst_eflv_mux_pad, GST_TYPE_FLV_MUX_PAD);

static GstStaticPadTemplate multitrack_audiosink_templ =
    GST_STATIC_PAD_TEMPLATE ("audio_%u",
    GST_PAD_SINK,
    GST_PAD_REQUEST,
    GST_STATIC_CAPS
    ("audio/mpeg, mpegversion = (int) 1, layer = (int) 3, channels = (int) { 1, 2 }, rate = (int) { 5512, 8000, 11025, 22050, 44100 }, parsed = (boolean) TRUE; "
        "audio/mpeg, mpegversion = (int) { 4, 2 }, stream-format = (string) raw; ")
    );

static GstStaticPadTemplate multitrack_videosink_templ =
    GST_STATIC_PAD_TEMPLATE ("video_%u",
    GST_PAD_SINK,
    GST_PAD_REQUEST,
    GST_STATIC_CAPS ("video/x-h264, stream-format=avc;"
        "video/x-h265, stream-format=hvc1;")
    );

static GstStaticPadTemplate audiosink_templ = GST_STATIC_PAD_TEMPLATE ("audio",
    GST_PAD_SINK,
    GST_PAD_REQUEST,
    GST_STATIC_CAPS (LEGACY_FLV_AUDIO_CAPS)
    );

static GstStaticPadTemplate videosink_templ = GST_STATIC_PAD_TEMPLATE ("video",
    GST_PAD_SINK,
    GST_PAD_REQUEST,
    GST_STATIC_CAPS (LEGACY_FLV_VIDEO_CAPS FLV_ENHANCED_VIDEO_CAPS)
    );


G_DEFINE_TYPE (GstEFlvMux, gst_eflv_mux, GST_TYPE_FLV_MUX);
GST_ELEMENT_REGISTER_DEFINE_WITH_CODE (eflvmux, "eflvmux",
    GST_RANK_PRIMARY, GST_TYPE_EFLV_MUX, flv_element_init (plugin));

static GstPad *
gst_eflv_mux_request_new_pad (GstElement * element, GstPadTemplate * templ,
    const gchar * req_name, const GstCaps * caps)
{
  GstPad *newpad;

  newpad = (GstPad *)
      GST_ELEMENT_CLASS (parent_class)->request_new_pad (element,
      templ, req_name, caps);

  if (newpad == NULL)
    goto could_not_create;

  gst_child_proxy_child_added (GST_CHILD_PROXY (element), G_OBJECT (newpad),
      GST_OBJECT_NAME (newpad));

  return newpad;

could_not_create:
  {
    GST_DEBUG_OBJECT (element, "could not create/add pad");
    return NULL;
  }
}

static void
gst_eflv_mux_release_pad (GstElement * element, GstPad * pad)
{
  GstEFlvMux *eflv_mux;

  eflv_mux = (GstEFlvMux *) (element);

  GST_DEBUG_OBJECT (eflv_mux, "release pad %s:%s", GST_DEBUG_PAD_NAME (pad));

  gst_child_proxy_child_removed (GST_CHILD_PROXY (eflv_mux), G_OBJECT (pad),
      GST_OBJECT_NAME (pad));

  GST_ELEMENT_CLASS (parent_class)->release_pad (element, pad);
}

static void
gst_eflv_mux_class_init (GstEFlvMuxClass * klass)
{
  GstElementClass *gstelement_class = (GstElementClass *) klass;

  gstelement_class->request_new_pad = gst_eflv_mux_request_new_pad;
  gstelement_class->release_pad = gst_eflv_mux_release_pad;

  gst_element_class_add_static_pad_template_with_gtype (gstelement_class,
      &multitrack_audiosink_templ, GST_TYPE_FLV_MUX_PAD);
  gst_element_class_add_static_pad_template_with_gtype (gstelement_class,
      &multitrack_videosink_templ, GST_TYPE_FLV_MUX_PAD);

  gst_element_class_add_static_pad_template_with_gtype (gstelement_class,
      &audiosink_templ, GST_TYPE_EFLV_MUX_PAD);
  gst_element_class_add_static_pad_template_with_gtype (gstelement_class,
      &videosink_templ, GST_TYPE_EFLV_MUX_PAD);

  gst_element_class_set_static_metadata (gstelement_class, "Enhanced FLV muxer",
      "Codec/Muxer",
      "Muxes multiple video/audio streams into an FLV stream in the extended format as per Enhnaced RTMP (V2) specification",
      "Taruntej Kanakamalla <tarun@centricular.com>");

  GST_DEBUG_CATEGORY_INIT (eflvmux_debug, "eflvmux", 0, "eFLV muxer");

  gst_type_mark_as_plugin_api (GST_TYPE_FLV_MUX_PAD, 0);
  gst_type_mark_as_plugin_api (GST_TYPE_EFLV_MUX_PAD, 0);
}

static void
gst_eflv_mux_pad_set_property (GObject * object, guint prop_id,
    const GValue * value, GParamSpec * pspec)
{
  GstEFlvMuxPad *pad = GST_EFLV_MUX_PAD (object);

  switch (prop_id) {
    case PROP_PAD_ENHANCED:
      GST_OBJECT_LOCK (pad);
      pad->parent_pad.is_eflv = g_value_get_boolean (value);
      GST_OBJECT_UNLOCK (pad);
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
}

static void
gst_eflv_mux_pad_get_property (GObject * object, guint prop_id,
    GValue * value, GParamSpec * pspec)
{
  GstEFlvMuxPad *pad = GST_EFLV_MUX_PAD (object);

  switch (prop_id) {
    case PROP_PAD_ENHANCED:
      g_value_set_boolean (value, pad->parent_pad.is_eflv);
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
}

static void
gst_eflv_mux_pad_class_init (GstEFlvMuxPadClass * klass)
{
  GObjectClass *gobject_class = (GObjectClass *) klass;

  gobject_class->set_property = gst_eflv_mux_pad_set_property;
  gobject_class->get_property = gst_eflv_mux_pad_get_property;

  g_object_class_install_property (gobject_class, PROP_PAD_ENHANCED,
      g_param_spec_boolean ("enhanced", "Enhanced FLV",
          "Determines whether to stream in Enhanced FLV or legacy FLV format",
          DEFAULT_PAD_ENHANCED, G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS));
}

static void
gst_eflv_mux_pad_init (GstEFlvMuxPad * pad)
{
}

static void
gst_eflv_mux_init (GstEFlvMux * mux)
{
  GST_DEBUG_OBJECT (mux, "eFLV muxer initialized");
}
