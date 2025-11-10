/* GStreamer object detection overlay
 * Copyright (C) <2024, 2025> Collabora Ltd.
 *  @author: Daniel Morin <daniel.morin@collabora.com>
 *
 * gsttensordecodebins.c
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
 * SECTION:element-tensordecodebin
 * @short_description: Find and instantiate compatible tensor decoder
 *
 * This element instantiate a tensor decoder compatible  with upstream caps.
 *
 * ## Example launch command:
 * |[
 * gst-launch-1.0 filesrc location=/onnx-models/images/bus.jpg !
 *  ! jpegdec ! videoconvert ! onnxinference execution-provider=cpu
 *    model-file=/onnx-models/models/ssd_mobilenet_v1_coco.onnx
 *  ! tensordecodebin ! objectdetectionoverlay ! videoconvert ! imagefreeze
 *  ! autovideosink
 * ]| Assuming the model is a object detection model this pipeline will instantiate
 * a tensor decoder compatible upstream tensor caps.
 *
 * Since: 1.28
 */

#include "gst/gstpad.h"
#ifdef HAVE_CONFI_H
#include "config.h"
#endif

#include "gsttensordecodebin.h"

#include <gst/gst.h>


GST_DEBUG_CATEGORY_STATIC (tensordecodebin_debug);
#define GST_CAT_DEFAULT tensordecodebin_debug

GST_ELEMENT_REGISTER_DEFINE (tensordecodebin, "tensordecodebin",
    GST_RANK_NONE, GST_TYPE_TENSORDECODEBIN);

#define DEFAULT_RAW_CAPS  \
  "video/x-raw; "         \
  "audio/x-raw; "         \
  "text/x-raw"

static GstStaticPadTemplate gst_tensordecodebin_sink_template =
GST_STATIC_PAD_TEMPLATE ("sink",
    GST_PAD_SINK,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS (DEFAULT_RAW_CAPS));

static GstStaticPadTemplate gst_tensordecodebin_src_template =
GST_STATIC_PAD_TEMPLATE ("src",
    GST_PAD_SRC,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS (DEFAULT_RAW_CAPS));

static gboolean
gst_tensordecodebin_sink_query (GstPad * pad, GstObject * parend, GstQuery *
    query);

static gboolean
gst_tensordecodebin_sink_event (GstPad * pad, GstObject * parent, GstEvent *
    event);

static void gst_tensordecodebin_finalize (GObject * object);

G_DEFINE_TYPE (GstTensorDecodeBin, gst_tensordecodebin, GST_TYPE_BIN);

static void
gst_tensordecodebin_class_init (GstTensorDecodeBinClass * klass)
{
  GObjectClass *gobject_class = (GObjectClass *) klass;
  GstElementClass *element_class = GST_ELEMENT_CLASS (klass);

  GST_DEBUG_CATEGORY_INIT (tensordecodebin_debug, "tensordecodebin", 0,
      "Tensor decode bin");

  /* Element description. */
  gst_element_class_set_static_metadata (element_class, "tensordecodebin",
      "Tensordecodebin",
      "Tensor Decode Bin", "Daniel Morin <daniel.morin@collabora.com>");

  gst_element_class_add_pad_template (element_class,
      gst_static_pad_template_get (&gst_tensordecodebin_src_template));

  gst_element_class_add_pad_template (element_class,
      gst_static_pad_template_get (&gst_tensordecodebin_sink_template));

  gobject_class->finalize = gst_tensordecodebin_finalize;
}

static void
gst_tensordecodebin_init (GstTensorDecodeBin * self)
{
  GstPadTemplate *pad_tmpl;
  pad_tmpl = gst_static_pad_template_get (&gst_tensordecodebin_sink_template);
  self->sinkpad = gst_ghost_pad_new_no_target_from_template ("sink", pad_tmpl);

  gst_clear_object (&pad_tmpl);
  pad_tmpl = gst_static_pad_template_get (&gst_tensordecodebin_src_template);
  self->srcpad = gst_ghost_pad_new_no_target_from_template ("src", pad_tmpl);
  gst_clear_object (&pad_tmpl);

  gst_pad_set_query_function (self->sinkpad, gst_tensordecodebin_sink_query);
  gst_pad_set_event_function_full (self->sinkpad,
      gst_tensordecodebin_sink_event, self, NULL);

  gst_element_add_pad (GST_ELEMENT (self), self->sinkpad);
  gst_element_add_pad (GST_ELEMENT (self), self->srcpad);
}

static void
gst_tensordecodebin_finalize (GObject * object)
{
  GstTensorDecodeBin *self = GST_TENSORDECODEBIN (object);
  g_list_free (self->tensordec_factories);
  G_OBJECT_CLASS (gst_tensordecodebin_parent_class)->finalize (object);
}

static gboolean
decoder_filter (GstPluginFeature * feature, GstTensorDecodeBin * self)
{
  const gchar *klass;
  const gchar *element_name;
  GstElementFactory *fact;
  GstElementClass *self_class = GST_ELEMENT_GET_CLASS (self);

  /* we only care about element factories */
  if (G_UNLIKELY (!GST_IS_ELEMENT_FACTORY (feature)))
    return FALSE;

  fact = GST_ELEMENT_FACTORY_CAST (feature);

  klass = gst_element_factory_get_metadata (fact, GST_ELEMENT_METADATA_KLASS);
  element_name = gst_element_factory_get_metadata (fact,
      GST_ELEMENT_METADATA_LONGNAME);

  /* Filter on Tensordecoder Klass */
  if (strstr (klass, "Tensordecoder")) {

    /* Skip ourself */
    if (strstr (element_name, gst_element_class_get_metadata (self_class,
                GST_ELEMENT_METADATA_LONGNAME)))
      return FALSE;

    /* Only keep element with rank equal or above marginal */
    if (gst_plugin_feature_get_rank (feature) < GST_RANK_MARGINAL)
      return FALSE;

    GST_DEBUG ("adding %s", GST_OBJECT_NAME (fact));
    return TRUE;
  }

  return FALSE;
}

/* function used to sort element features
 * Copy-pasted from decodebin */
static gint
compare_ranks (GstPluginFeature * f1, GstPluginFeature * f2)
{
  gint diff;
  const gchar *rname1, *rname2;

  diff = gst_plugin_feature_get_rank (f2) - gst_plugin_feature_get_rank (f1);
  if (diff != 0)
    return diff;

  rname1 = gst_plugin_feature_get_name (f1);
  rname2 = gst_plugin_feature_get_name (f2);

  diff = strcmp (rname2, rname1);

  return diff;
}


static GList *
gst_tensordecodebin_get_or_load_tensordec_factories (GstTensorDecodeBin * self)
{
  guint cookie;
  GList *all_tensordec_factories;

  GST_OBJECT_LOCK (self);
  cookie = gst_registry_get_feature_list_cookie (gst_registry_get ());
  if (!self->tensordec_factories || self->factories_cookie != cookie) {
    GST_OBJECT_UNLOCK (self);

    if (!self->tensordec_factories)
      g_list_free (self->tensordec_factories);

    all_tensordec_factories =
        g_list_sort (gst_registry_feature_filter (gst_registry_get (),
            (GstPluginFeatureFilter) decoder_filter, FALSE, self),
        (GCompareFunc) compare_ranks);

    GST_OBJECT_LOCK (self);
    self->tensordec_factories = all_tensordec_factories;
  }

  GST_OBJECT_UNLOCK (self);

  return self->tensordec_factories;
}

static gboolean
gst_tensordecodebin_sink_event (GstPad * pad, GstObject * parent, GstEvent *
    event)
{
  gboolean ret = TRUE;
  GstTensorDecodeBin *self = GST_TENSORDECODEBIN (parent);
  GstElement *e = NULL;
  GstPad *sinkpad = NULL, *srcpad = NULL;
  GstCaps *ecaps = NULL;
  GstElementFactory *factory;
  GList *factories;
  const GstStructure *s;
  const GValue *v;

  switch (GST_EVENT_TYPE (event)) {
    case GST_EVENT_CAPS:
    {
      gst_event_parse_caps (event, &ecaps);

      /* We check all tensor group can be handled by a tensor decoder */
      s = gst_caps_get_structure (ecaps, 0);
      v = gst_structure_get_value (s, "tensors");

      if (v == NULL) {
        /* No tensor caps, we don't need any tensor decoder */
        goto fail;

      } else {

        factories = gst_tensordecodebin_get_or_load_tensordec_factories (self);
        for (GList * f = factories; f; f = g_list_next (f)) {
          factory = GST_ELEMENT_FACTORY (f->data);
          e = gst_element_factory_create (factory, NULL);
          sinkpad = gst_element_get_static_pad (e, "sink");

          if (gst_pad_query_accept_caps (sinkpad, ecaps)) {
            if (!gst_bin_add (GST_BIN (self), e)) {
              GST_ERROR_OBJECT (self, "Failed to add tensor decoder");
              goto fail;
            } else {
              if (gst_debug_category_get_threshold (GST_CAT_DEFAULT) >=
                  GST_LEVEL_DEBUG) {
                gchar *decoder_name = gst_element_get_name (e);
                GST_DEBUG_OBJECT (self, "selected tensor decoder: %s",
                    decoder_name);
                g_free (decoder_name);
              }

              if (srcpad) {
                if (gst_pad_link (srcpad, sinkpad) != GST_PAD_LINK_OK)
                  goto fail;

                gst_clear_object (&srcpad);
              } else {
                if (!gst_ghost_pad_set_target (GST_GHOST_PAD (self->sinkpad),
                        sinkpad)) {
                  GST_ERROR_OBJECT (self, "Failed to set sinkpad target");
                  goto fail;
                }
              }

              gst_object_unref (sinkpad);
              srcpad = gst_element_get_static_pad (e, "src");

              gst_element_sync_state_with_parent (e);
            }
          } else {
            gst_clear_object (&sinkpad);
            gst_clear_object (&e);
          }
        }
      }

      if (!srcpad || !gst_ghost_pad_set_target (GST_GHOST_PAD (self->srcpad),
              srcpad)) {
        GST_ERROR_OBJECT (self, "Failed to set srcpad target");
        goto fail;
      }

      gst_clear_object (&srcpad);

      ret = gst_pad_event_default (pad, parent, event);
      break;
    }
    default:
      ret = gst_pad_event_default (pad, parent, event);
  }

done:
  return ret;

fail:

  for (; GST_BIN (self)->children;) {
    gst_element_set_state (GST_ELEMENT ((GST_BIN (self)->children)->data),
        GST_STATE_NULL);
    gst_bin_remove (GST_BIN (self),
        GST_ELEMENT ((GST_BIN (self)->children)->data));
  }

  gst_clear_object (&srcpad);
  gst_clear_object (&sinkpad);
  gst_clear_object (&e);
  gst_caps_unref (ecaps);
  ret = FALSE;
  goto done;
}

static GstCaps *
_get_tensordecoders_caps (GstTensorDecodeBin * self)
{
  GstElementFactory *f;
  GstElement *e;
  GstPad *sinkpad;
  GstCaps *caps, *acc_caps = NULL;
  GList *factories = gst_tensordecodebin_get_or_load_tensordec_factories (self);
  acc_caps = gst_caps_new_empty ();
  for (GList * tmp = factories; tmp; tmp = g_list_next (tmp)) {
    f = GST_ELEMENT_FACTORY (tmp->data);
    e = gst_element_factory_create (f, NULL);
    sinkpad = gst_element_get_static_pad (e, "sink");
    caps = gst_pad_get_pad_template_caps (sinkpad);
    acc_caps = gst_caps_merge (acc_caps, caps);

    gst_object_unref (sinkpad);
    gst_object_unref (e);
  }

  return acc_caps;
}

static gboolean
gst_tensordecodebin_sink_query (GstPad * pad, GstObject * parent, GstQuery *
    query)
{
  gboolean ret;
  GstTensorDecodeBin *self = GST_TENSORDECODEBIN (parent);

  switch (query->type) {
    case GST_QUERY_CAPS:
    {
      GstCaps *acc_caps;
      acc_caps = _get_tensordecoders_caps (self);
      gst_query_set_caps_result (query, acc_caps);
      gst_caps_unref (acc_caps);
      ret = TRUE;
      break;
    }
    case GST_QUERY_ACCEPT_CAPS:
    {
      GstCaps *caps, *acc_caps = NULL;
      acc_caps = _get_tensordecoders_caps (self);
      gst_query_parse_accept_caps (query, &caps);
      gst_query_set_accept_caps_result (query, gst_caps_can_intersect (acc_caps,
              caps));
      gst_caps_unref (acc_caps);
      ret = TRUE;
      break;
    }
    default:
      ret = gst_pad_query_default (pad, parent, query);
      break;
  }

  return ret;
}
