/*
 * GStreamer gstreamer-yolotensordecoder
 * Copyright (C) 2024 Collabora Ltd.
 *  Authors: Daniel Morin <daniel.morin@collabora.com>
 *           Vineet Suryan <vineet.suryan@collabora.com>
 *           Santosh Mahto <santosh.mahto@collabora.com>
 *
 * gstyolotensordecoder.c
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
 * SECTION:element-yolotensordecoder.c
 * @short_description: Decode tensors from YOLO/FastSAM detection models
 *
 * This element can parse per-buffer inference tensors meta data generated
 * by an upstream inference element
 *
 *
 * ## Example launch command:
 *
 * Test image file, model file and labels file can be found here :
 * https://gitlab.collabora.com/gstreamer/onnx-models
 *
 *  GST_DEBUG=yolotensordecoder:6 \
 *  gst-launch-1.0 multifilesrc location=bus.jpg  ! decodebin \
 *  ! videoconvertscale add-borders=1 qos=false ! 'video/x-raw,pixel-aspect-ratio=1/1' ! \
 *  onnxinference execution-provider=cpu model-file=./yolov8s.onnx input-image-format=chw \
 *  input-tensor-offset=0 input-tensor-scale=255.0 qos=false ! \
 *  yolotensordecoder class-confidence-threshold=0.1  max-detections=10  qos=false \
 *  label-file=COCO_classes.txt ! \
 *  objectdetectionoverlay object-detection-outline-color=0xFF0000FF draw-labels=true  ! \
 *  videoconvert ! xvimagesink
 *
 *  The original repository of the Yolo is located at
 *  https://github.com/ultralytics/ultralytics.
 *  For easy experimentation, the models based on Yolo architecture in Onnx
 *  format can be found at https://col.la/gstonnxmodels . This model already
 *  has tensors name embedded matching default values of tensors-masks-name
 *  and tensors-logits-name properties. It's also possible to embed tensor-ids
 *  into any model based on Yolo architecture to allow this tensor-decoder
 *  to decode tensors.This process is described in the Readme of
 *  repository: https://col.la/gstonnxmodels"
 */

#ifdef HAVE_CONFI_H
#include "config.h"
#endif

#include "gstyolotensordecoder.h"

#include <gst/analytics/analytics.h>
#include <gst/analytics/gstanalytics_image_util.h>
#include <gio/gio.h>

#include <math.h>

G_DEFINE_INTERFACE (GstTensorDecoder, gst_tensor_decoder, G_TYPE_OBJECT);

#define GST_MODEL_YOLO_DETECTION_MASK \
  "Gst.Model.Yolo.Segmentation.Masks"

GST_DEBUG_CATEGORY_STATIC (yolo_od_tensor_decoder_debug);
#define GST_CAT_DEFAULT yolo_od_tensor_decoder_debug

GST_ELEMENT_REGISTER_DEFINE (yolo_tensor_decoder, "yolotensordecoder",
    GST_RANK_PRIMARY, GST_TYPE_YOLO_OD_TENSOR_DECODER);

/* No of mask weights in mask_tensor will be 32 */
#define YOLO_MASKS_WEIGHT_LENGTH 32
#define YOLO_MASKS_TENSOR_N_DIMS 3

/* GstYoloTensorDecoder properties, see properties description in
 * gst_yolo_tensor_decoder_class_init for more details. */
enum
{
  PROP_0,
  PROP_BOX_CONFI_THRESH,
  PROP_CLS_CONFI_THRESH,
  PROP_IOU_THRESH,
  PROP_MAX_DETECTION,
  PROP_LABEL_FILE
};

/* For debug purpose */
typedef struct _DebugCandidates
{
  gpointer self;
  gsize fields;                 /* Fields count do debug */
  gsize offset;                 /* Fields offset */
  gsize start;                  /* First field index to debug */
} DebugCandidates;

/* Specify the range of confidence level in tensor output*/
typedef struct _ConfidenceRange
{
  gsize start;                  /* Start index of confidence level */
  gsize end;                    /* End index of confidence level */
  gsize step;                   /* Step size of next confidence level index */
} ConfidenceRange;

/* Default properties value */
static const gfloat DEFAULT_BOX_CONFI_THRESH = 0.4f;
static const gfloat DEFAULT_CLS_CONFI_THRESH = 0.4f;
static const gfloat DEFAULT_IOU_THRESH = 0.7f;
static const gsize DEFAULT_MAX_DETECTION = 100;

/* Global variable storing class for OD. Generally OD has class
 * and we need to provide one but this class is just a placeholder.*/
GQuark OOI_CLASS_ID;

/* GStreamer element srcpad template. Template of a srcpad that can receive
 * any raw video. */
static GstStaticPadTemplate gst_yolo_tensor_decoder_src_template =
GST_STATIC_PAD_TEMPLATE ("src",
    GST_PAD_SRC,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS ("video/x-raw"));

/* GStreamer element sinkpad template. Template of a sinkpad that can receive
 * any raw video. */
static GstStaticPadTemplate gst_yolo_tensor_decoder_sink_template =
GST_STATIC_PAD_TEMPLATE ("sink",
    GST_PAD_SINK,
    GST_PAD_ALWAYS,
    GST_STATIC_CAPS ("video/x-raw"));

/* GstTensorDecoder Interface implementations Prototypes */
static void gst_yolo_od_tensor_decoder_interface_init (GstTensorDecoderInterface
    * iface);
static gboolean gst_yolo_od_tensor_decoder_get_tensor (GstTensorDecoder *
    object, GstBuffer * buf);
static void gst_yolo_od_tensor_decoder_decode_masks_f32 (GstTensorDecoder
    * object, GstAnalyticsRelationMeta * rmeta);

/* GstYoloOdTensorDecoder Prototypes */
static gboolean gst_yolo_tensor_decoder_set_caps (GstBaseTransform * trans,
    GstCaps * incaps, GstCaps * outcaps);
static void gst_yolo_od_tensor_decoder_set_property (GObject * object,
    guint prop_id, const GValue * value, GParamSpec * pspec);
static void gst_yolo_od_tensor_decoder_get_property (GObject * object,
    guint prop_id, GValue * value, GParamSpec * pspec);
static gboolean gst_yolo_od_tensor_decoder_stop (GstBaseTransform * trans);
static GstFlowReturn gst_yolo_od_tensor_decoder_transform_ip (GstBaseTransform *
    trans, GstBuffer * buf);
static void gst_yolo_od_tensor_decoder_finalize (GObject * object);

G_DEFINE_TYPE_WITH_CODE (GstYoloOdTensorDecoder, gst_yolo_od_tensor_decoder,
    GST_TYPE_BASE_TRANSFORM, G_IMPLEMENT_INTERFACE (GST_TYPE_TENSOR_DECODER,
        gst_yolo_od_tensor_decoder_interface_init));

static void
gst_tensor_decoder_default_init (GstTensorDecoderInterface * iface)
{
  iface->get_tensor = NULL;
  iface->decode_add_meta = NULL;
}

static void
gst_yolo_od_tensor_decoder_interface_init (GstTensorDecoderInterface * iface)
{
  iface->get_tensor = gst_yolo_od_tensor_decoder_get_tensor;
  iface->decode_add_meta = gst_yolo_od_tensor_decoder_decode_masks_f32;
}

static GArray *
read_labels (const char *labels_file)
{
  GArray *array;
  GFile *file = g_file_new_for_path (labels_file);
  GFileInputStream *file_stream;
  GDataInputStream *data_stream;
  GError *error = NULL;
  gchar *line;

  file_stream = g_file_read (file, NULL, &error);
  g_object_unref (file);
  if (!file_stream) {
    GST_WARNING ("Could not open file %s: %s\n", labels_file, error->message);
    g_clear_error (&error);
    return NULL;
  }

  data_stream = g_data_input_stream_new (G_INPUT_STREAM (file_stream));
  g_object_unref (file_stream);

  array = g_array_new (FALSE, FALSE, sizeof (GQuark));

  while ((line = g_data_input_stream_read_line (data_stream, NULL, NULL,
              &error))) {
    GQuark label = g_quark_from_string (line);
    g_array_append_val (array, label);
    g_free (line);
  }

  g_object_unref (data_stream);

  if (error) {
    GST_WARNING ("Could not open file %s: %s", labels_file, error->message);
    g_array_free (array, TRUE);
    g_clear_error (&error);
    return NULL;
  }

  if (array->len == 0) {
    g_array_free (array, TRUE);
    return NULL;
  }

  return array;
}

static gboolean
gst_yolo_od_tensor_decoder_get_tensor (GstTensorDecoder * object,
    GstBuffer * buf)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (object);
  GstTensorMeta *tensor_meta;

  /* Retrieve all TensorMeta attach the buffer */
  tensor_meta = gst_buffer_get_tensor_meta (buf);
  if (!tensor_meta) {
    GST_LOG_OBJECT (self, "No tensor meta");
    return FALSE;
  }

  GST_LOG_OBJECT (self, "Num tensors %zu", tensor_meta->num_tensors);

  self->masks_tensor =
      (GstTensor *) gst_tensor_meta_get_typed_tensor (tensor_meta,
      self->mask_tensor_id, GST_TENSOR_DATA_TYPE_FLOAT32,
      GST_TENSOR_DIM_ORDER_ROW_MAJOR, YOLO_MASKS_TENSOR_N_DIMS, NULL);

  if (!self->masks_tensor) {
    GST_INFO_OBJECT (self, "Couldn't find mask tensor, skipping");
    return FALSE;
  }

  return TRUE;
}

static gboolean
gst_yolo_tensor_decoder_set_caps (GstBaseTransform * trans, GstCaps * incaps,
    GstCaps * outcaps)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (trans);

  if (!gst_video_info_from_caps (&self->video_info, incaps)) {
    GST_ERROR_OBJECT (self, "Failed to parse caps");
    return FALSE;
  }

  if (gst_base_transform_is_passthrough (trans)) {
    GST_ERROR_OBJECT (self, "Failed. Can't handle passthrough");
    return FALSE;
  }

  return TRUE;
}

static void
gst_yolo_od_tensor_decoder_set_property (GObject * object, guint prop_id,
    const GValue * value, GParamSpec * pspec)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (object);
  const gchar *filename;

  switch (prop_id) {
    case PROP_BOX_CONFI_THRESH:
      self->box_confi_thresh = g_value_get_float (value);
      break;
    case PROP_CLS_CONFI_THRESH:
      self->cls_confi_thresh = g_value_get_float (value);
      break;
    case PROP_IOU_THRESH:
      self->iou_thresh = g_value_get_float (value);
      break;
    case PROP_MAX_DETECTION:
      self->max_detection = g_value_get_uint (value);
      break;
    case PROP_LABEL_FILE:
    {
      GArray *labels;

      filename = g_value_get_string (value);
      labels = read_labels (filename);

      if (labels) {
        g_free (self->label_file);
        self->label_file = g_strdup (filename);
        g_clear_pointer (&self->labels, g_array_unref);
        self->labels = labels;
      } else {
        GST_WARNING_OBJECT (self, "Label file '%s' not found!", filename);
      }
      break;
    }
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
}

static void
gst_yolo_od_tensor_decoder_get_property (GObject * object, guint prop_id,
    GValue * value, GParamSpec * pspec)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (object);

  switch (prop_id) {
    case PROP_BOX_CONFI_THRESH:
      g_value_set_float (value, self->box_confi_thresh);
      break;
    case PROP_CLS_CONFI_THRESH:
      g_value_set_float (value, self->cls_confi_thresh);
      break;
    case PROP_IOU_THRESH:
      g_value_set_float (value, self->iou_thresh);
      break;
    case PROP_MAX_DETECTION:
      g_value_set_uint (value, self->max_detection);
      break;
    case PROP_LABEL_FILE:
      g_value_set_string (value, self->label_file);
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
      break;
  }
}

static gboolean
gst_yolo_od_tensor_decoder_stop (GstBaseTransform * trans)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (trans);

  g_clear_pointer (&self->sel_candidates, g_ptr_array_unref);
  g_clear_pointer (&self->selected, g_ptr_array_unref);
  g_clear_pointer (&self->od_mtds, g_array_unref);
  if (self->candidate_offsets)
    g_hash_table_destroy (self->candidate_offsets);

  return TRUE;
}

static void
gst_yolo_od_tensor_decoder_class_init (GstYoloOdTensorDecoderClass * klass)
{
  GObjectClass *gobject_class = (GObjectClass *) klass;
  GstElementClass *element_class = (GstElementClass *) klass;
  GstBaseTransformClass *basetransform_class = (GstBaseTransformClass *) klass;

  /* Define GstYoloTensorDecoder debug category. */
  GST_DEBUG_CATEGORY_INIT (yolo_od_tensor_decoder_debug,
      "yolotensordecoder", 0, "Tensor decoder for Yolo detection models");

  /* Set GObject vmethod to get and set property */
  gobject_class->set_property = gst_yolo_od_tensor_decoder_set_property;
  gobject_class->get_property = gst_yolo_od_tensor_decoder_get_property;

  /* Define GstYoloTensorDecoder properties using GObject properties
   * interface.*/

  /**
   * GstYoloTensorDecoder:box-confidence-threshold
   *
   * Threshold on boxes location confidence level
   *
   * Since: 1.26
   */
  g_object_class_install_property (G_OBJECT_CLASS (klass),
      PROP_BOX_CONFI_THRESH,
      g_param_spec_float ("box-confidence-threshold",
          "Box location confidence threshold",
          "Boxes with a location confidence level inferior to this threshold "
          "will be excluded",
          0.0, 1.0, DEFAULT_BOX_CONFI_THRESH,
          (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)));

  /**
   * GstYoloTensorDecoder:class-confidence-threshold
   *
   * Threshold on object class confidence level
   *
   * Since: 1.26
   */
  g_object_class_install_property (G_OBJECT_CLASS (klass),
      PROP_CLS_CONFI_THRESH,
      g_param_spec_float ("class-confidence-threshold",
          "Class confidence threshold",
          "Classes with a confidence level inferior to this threshold "
          "will be excluded",
          0.0, 1.0, DEFAULT_CLS_CONFI_THRESH,
          (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)));

  /**
   * GstYoloTensorDecoder:class-confidence-threshold
   *
   * Threshold on maximum intersection-over-union between bounding boxes to
   * consider them distinct.
   *
   * Since: 1.26
   */
  g_object_class_install_property (G_OBJECT_CLASS (klass),
      PROP_IOU_THRESH,
      g_param_spec_float ("iou-threshold",
          "Maximum IOU threshold",
          "Maximum intersection-over-union between bounding boxes to "
          "consider them distinct.",
          0.0, 1.0, DEFAULT_IOU_THRESH,
          (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)));

  /**
   * GstYoloTensorDecoder:max-detections
   *
   * Threshold on maximum object/masks detections
   *
   * Since: 1.26
   */
  g_object_class_install_property (G_OBJECT_CLASS (klass),
      PROP_MAX_DETECTION,
      g_param_spec_uint ("max-detections",
          "Maximum object/masks detections.",
          "Maximum object/masks detections.",
          1, G_MAXUINT, DEFAULT_MAX_DETECTION,
          (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)));

  /**
   * GstYoloTensorDecoder:label-file
   *
   * Label file
   *
   * Since: 1.26
   */
  g_object_class_install_property (G_OBJECT_CLASS (klass), PROP_LABEL_FILE,
      g_param_spec_string ("label-file",
          "Label file", "Label file", NULL, (GParamFlags)
          (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)));


  /* Element description. */
  gst_element_class_set_static_metadata (element_class, "yoloodtensordecoder",
      "Tensordecoder/Video",
      "Decode tensors output from the inference of YOLO Object Detection or FastSAM model (Detection)"
      "on video frames. This works on YOLO version 5 and later(v11), and FastSAM models.",
      "Daniel Morin <daniel.morin@collabora.com>, Santosh Mahto <santosh.mahto@collabora.com>");

  /* Add pads to element base on pad template defined earlier */
  gst_element_class_add_pad_template (element_class,
      gst_static_pad_template_get (&gst_yolo_tensor_decoder_src_template));
  gst_element_class_add_pad_template (element_class,
      gst_static_pad_template_get (&gst_yolo_tensor_decoder_sink_template));

  /* Set GstBaseTransform vmethod transform_ip. This methode is called
   * by the srcpad when it receive buffer. ip stand for in-place meaning the
   * buffer remain unchanged by the element. Tensor-decoder only monitor
   * buffer it receive for a meta attach to the buffer that is a GstTensorMeta
   * and has a tensor-id can be handled by GstYoloTensorDecoder. */
  basetransform_class->transform_ip =
      GST_DEBUG_FUNCPTR (gst_yolo_od_tensor_decoder_transform_ip);

  /* Set GstBaseTransform set_caps vmethod. This will be called once the
   * capability negotiation has been completed. We will be able to extract
   * resolution from this callback. */
  basetransform_class->set_caps =
      GST_DEBUG_FUNCPTR (gst_yolo_tensor_decoder_set_caps);

  /* Set GObject vmethod finalize */
  basetransform_class->stop = gst_yolo_od_tensor_decoder_stop;

  /* Set GObject vmethod finalize */
  gobject_class->finalize = gst_yolo_od_tensor_decoder_finalize;

  /* Calculate the class id placeholder (also a quark) that will be set
   * as label if object if labels are not provided via label-file. */
  OOI_CLASS_ID = g_quark_from_static_string ("Yolo-None");
}

static void
gst_yolo_od_tensor_decoder_init (GstYoloOdTensorDecoder * self)
{
  /* GstYoloTensorDecoder instance initialization */
  self->box_confi_thresh = DEFAULT_BOX_CONFI_THRESH;
  self->cls_confi_thresh = DEFAULT_CLS_CONFI_THRESH;
  self->iou_thresh = DEFAULT_IOU_THRESH;
  self->max_detection = DEFAULT_MAX_DETECTION;
  self->sel_candidates = NULL;
  self->selected = NULL;
  self->masks_tensor = NULL;
  self->od_mtds = NULL;
  self->candidate_offsets = NULL;
  self->mask_tensor_id =
      g_quark_from_static_string (GST_MODEL_YOLO_DETECTION_MASK);
  gst_base_transform_set_passthrough (GST_BASE_TRANSFORM (self), FALSE);
}

static GstFlowReturn
gst_yolo_od_tensor_decoder_transform_ip (GstBaseTransform * trans,
    GstBuffer * buf)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (trans);
  GstTensorDecoderInterface *tensor_decoder_iface =
      GST_TENSOR_DECODER_GET_IFACE (self);
  GstAnalyticsRelationMeta *rmeta;

  if (!tensor_decoder_iface->get_tensor ((GstTensorDecoder *) self, buf)) {
    return GST_FLOW_OK;
  }

  g_return_val_if_fail (self->masks_tensor != NULL, GST_FLOW_ERROR);

  static GstAnalyticsRelationMetaInitParams rmeta_init_params = {
    .initial_buf_size = 1024,
    .initial_relation_order = 10
  };

  /* Retrieve or attach an analytics-relation-meta to the buffer.
   * Analytics-relation-meta are container that can reveive multiple
   * analytics-meta, like OD and Segmentation. The following call will only
   * retrieve an analytics-relation-meta if it exist or create one if it
   * does not exist. */
  rmeta = gst_buffer_add_analytics_relation_meta_full (buf, &rmeta_init_params);
  g_assert (rmeta != NULL);

  /* Decode masks_tensor and attach the information in a structured way
   * to rmeta. */
  tensor_decoder_iface->decode_add_meta ((GstTensorDecoder *) self, rmeta);

  return GST_FLOW_OK;
}

static void
gst_yolo_od_tensor_decoder_finalize (GObject * object)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (object);

  g_free (self->label_file);
  g_clear_pointer (&self->labels, g_array_unref);

  G_OBJECT_CLASS (gst_yolo_od_tensor_decoder_parent_class)->finalize (object);
}

/* Extract bounding box from tensor data */
static void
gst_yolo_tensor_decoder_convert_bbox (gfloat * candidate, gsize * offset,
    BBox * bbox)
{
  gfloat w = *(candidate + offset[2]);
  gfloat h = *(candidate + offset[3]);
  bbox->x = *(candidate + offset[0]) - (w / 2);
  bbox->y = *(candidate + offset[1]) - (h / 2);
  bbox->w = w + 0.5;
  bbox->h = h + 0.5;
}

/* Calculate iou between boundingbox of candidate c1 and c2
 */
static gfloat
gst_yolo_tensor_decoder_iou (gfloat * c1, gfloat * c2, gsize * offset,
    BBox * bb1, BBox * bb2)
{
  gst_yolo_tensor_decoder_convert_bbox (c1, offset, bb1);
  gst_yolo_tensor_decoder_convert_bbox (c2, offset, bb2);
  return gst_analytics_image_util_iou_int (bb1->x, bb1->y, bb1->w, bb1->h,
      bb2->x, bb2->y, bb2->w, bb2->h);
}

/* Utility function to find maxmum confidence value across classes
 * specified by range.
 */
static gfloat
gst_yolo_tensor_decoder_find_max_class_confidence (const gfloat * c,
    const ConfidenceRange * c_range, gsize * max_class_ofs)
{
  gfloat max_val = 0.0;
  for (gsize i = c_range->start; i <= c_range->end; i += c_range->step) {
    if (*(c + i) > max_val) {
      max_val = *(c + i);
      *max_class_ofs = i;
    }
  }
  return max_val;
}

/* Compare c1 and c2
 * Utility function for sorting candiates based on the a field identified
 * by offset.
 */
static gint
gst_yolo_tensor_decoder_sort_candidates (gconstpointer c1, gconstpointer c2,
    gpointer range)
{
  ConfidenceRange *c_range = (ConfidenceRange *) range;
  const gfloat *candidate1 = *((gfloat **) c1);
  const gfloat *candidate2 = *((gfloat **) c2);
  gfloat max_c1_confi;
  gfloat max_c2_confi;
  gsize offset;

  if (candidate1[c_range->start] <= -1.0) {
    offset = (gsize) (-candidate1[c_range->start]);
    max_c1_confi = candidate1[offset];
  } else {
    max_c1_confi = candidate1[c_range->start];
  }

  if (candidate2[c_range->start] <= -1.0) {
    offset = (gsize) (-candidate2[c_range->start]);
    max_c2_confi = candidate2[offset];
  } else {
    max_c2_confi = candidate2[c_range->start];
  }

  return max_c1_confi < max_c2_confi ? 1 : max_c1_confi > max_c2_confi ? -1 : 0;
}

static void
gst_yolo_tensor_decoder_debug_print_candidate (gpointer candidate_,
    gpointer data)
{
  DebugCandidates *ctx = data;
  const gfloat *candidate = candidate_;

  for (gsize i = ctx->start; i < ctx->fields + ctx->start; i++) {
    GST_TRACE_OBJECT (ctx->self, "Field %lu: %f", i,
        *(candidate + (i * ctx->offset)));
  }
}

static gboolean
gst_yolo_tensor_decoder_decode_valid_bb (GstYoloOdTensorDecoder * self,
    gfloat x, gfloat y, gfloat w, gfloat h)
{
  GstYoloOdTensorDecoder *parent = GST_YOLO_OD_TENSOR_DECODER (self);

  if (x > (GST_VIDEO_INFO_WIDTH (&parent->video_info)))
    return FALSE;
  if (y > (GST_VIDEO_INFO_HEIGHT (&parent->video_info)))
    return FALSE;
  if (x < -(gfloat) (GST_VIDEO_INFO_WIDTH (&parent->video_info) / 2.0))
    return FALSE;
  if (y < -(gfloat) (GST_VIDEO_INFO_HEIGHT (&parent->video_info) / 2.0))
    return FALSE;
  if (w <= 0)
    return FALSE;
  if (h <= 0)
    return FALSE;
  if (w > (GST_VIDEO_INFO_WIDTH (&parent->video_info)))
    return FALSE;
  if (h > (GST_VIDEO_INFO_HEIGHT (&parent->video_info)))
    return FALSE;

  return TRUE;
}

static void
gst_yolo_od_tensor_decoder_decode_masks_f32 (GstTensorDecoder * object,
    GstAnalyticsRelationMeta * rmeta)
{
  GstYoloOdTensorDecoder *self = GST_YOLO_OD_TENSOR_DECODER (object);
  GstMapInfo map_info_masks;
  gfloat *candidate, **candidates, iou, confid = -1.0;
  gboolean rv, keep;
  gsize offset, x_offset, y_offset, w_offset, h_offset, offsets[4];
  GPtrArray *sel_candidates = self->sel_candidates, *selected = self->selected;
  BBox bb1, bb2;
  GstAnalyticsODMtd od_mtd;
  ConfidenceRange c_range;
  gsize max_class_offset = 0, class_index;
  GQuark class_quark = OOI_CLASS_ID;
  GstTensor *masks_tensor = self->masks_tensor;

  /* Retrieve memory at index 0 and map it in READWRITE mode */
  masks_tensor->data = gst_buffer_make_writable (masks_tensor->data);
  rv = gst_buffer_map (self->masks_tensor->data, &map_info_masks,
      GST_MAP_READWRITE);
  g_assert (rv);

  GST_LOG_OBJECT (self, "Mask Tensor shape dims %zu", masks_tensor->num_dims);

  /* Trace masks tensor dimensions */
  if (gst_debug_category_get_threshold (GST_CAT_DEFAULT) >= GST_LEVEL_TRACE) {
    for (gsize i = 0; i < masks_tensor->num_dims; i++) {
      GST_TRACE_OBJECT (self, "Masks Tensor dim %zu: %zu", i,
          masks_tensor->dims[i]);
    }
  }

  /* Allocated array to store selected candidates */
  if (sel_candidates == NULL) {
    /* Number of candidates can be large, keep the array to avoid frequent
     * allocation */
    sel_candidates = g_ptr_array_new_full (masks_tensor->dims[2], NULL);
    self->sel_candidates = sel_candidates;
    selected = g_ptr_array_new_full (masks_tensor->dims[2], NULL);
    self->selected = selected;
    self->od_mtds = g_array_new (FALSE, FALSE, sizeof (GstAnalyticsODMtd));
    self->candidate_offsets = g_hash_table_new (g_direct_hash, g_direct_equal);
  } else {
    /* Reset lengths when we re-use arrays */
    g_ptr_array_set_size (sel_candidates, 0);
    g_ptr_array_set_size (selected, 0);
    g_array_set_size (self->od_mtds, 0);
    g_hash_table_remove_all (self->candidate_offsets);
  }

  /* masks_tensor->dims[2] contain the number of candidates. Let's call the
   * number of candidates C. We store this value in offset as we use it
   * calculate the offset of candidate fields. The variable #data_masks above point
   * at the masks tensor data, but candidates data is organize like a plane.
   * Candidates bbox X coord fields from 0 to C start at the begining of the
   * tensor data and are continguous in memory, followed by all candidates
   * field Y, followed by field W, ... followed by field class confidence level,
   * ..., followed by all candidates mask0, ..., followed by all candidates
   * mask31. Bellow we pre-calculate each field offset relative to the
   * candidate pointer (pointer to field X), which will allow us to easily
   * access each candiates field.
   * */
  offset = masks_tensor->dims[2];
  x_offset = 0;
  y_offset = offset;
  w_offset = 2 * offset;
  h_offset = 3 * offset;
  /* first index that contain confidence level */
  c_range.start = 4 * offset;
  /* Last index that contains confidence level */
  c_range.end = (masks_tensor->dims[1] - YOLO_MASKS_WEIGHT_LENGTH - 1) * offset;
  /* Step between class confidence level */
  c_range.step = offset;
  offsets[0] = x_offset;
  offsets[1] = y_offset;
  offsets[2] = w_offset;
  offsets[3] = h_offset;

#define BB_X(candidate) candidate[x_offset]
#define BB_Y(candidate) candidate[y_offset]
#define BB_W(candidate) candidate[w_offset]
#define BB_H(candidate) candidate[h_offset]

  candidate = (gfloat *) map_info_masks.data;
  for (gsize c_idx = 0; c_idx < masks_tensor->dims[2]; c_idx++) {
    /* Yolo have multiple class, so maximum confidence level across all class is used
     * to evaluate the relevance of the candidate. Here we filter candidates
     * based on their class confidence level.*/
    gfloat max_confidence =
        gst_yolo_tensor_decoder_find_max_class_confidence (candidate, &c_range,
        &max_class_offset);
    if (max_confidence > self->cls_confi_thresh
        && gst_yolo_tensor_decoder_decode_valid_bb (self,
            BB_X (candidate), BB_Y (candidate), BB_W (candidate),
            BB_H (candidate))) {

      /* We need a way to keep track of the class with maximum confidence. At
       * this level we're operating on a large number of candidate. Candidates
       * will be sorted and filtered later one. Here we use an inplace method
       * to store the offset of the class with highest confidence level. If
       * the class with highest confidence level is the first one we keep it's
       * value as-is, otherwise we overwrite the first class confidence level
       * with the value of the -offset of the class with maximum confidence. */
      if (max_class_offset != c_range.start) {
        candidate[c_range.start] = -(float) (max_class_offset);
      }

      g_ptr_array_add (sel_candidates, candidate);
      GST_TRACE_OBJECT (self,
          "%lu: x,y=(%f;%f) w,h=(%f;%f), s=%f c=%f",
          c_idx,
          candidate[x_offset],
          candidate[y_offset],
          candidate[w_offset],
          candidate[h_offset],
          candidate[w_offset] * candidate[h_offset], max_confidence);
    }

    /* Pointer arithmetic, going to the next candidate. This is the candidate
     * pointer that is now incremented to the next candidate which is also
     * the field X of the next candidate.*/
    candidate += 1;
  }

  GST_LOG_OBJECT (self, "Selected candidates count: %u", sel_candidates->len);

  /* We sort the remaining candidates because, in the next selection phase we
   * have a maximum and we want to make sure that considered only the candidates
   * with the highest class confidence level before potentially reaching the
   * maximum.*/
  g_ptr_array_sort_with_data (sel_candidates,
      gst_yolo_tensor_decoder_sort_candidates, &c_range);

  if (gst_debug_category_get_threshold (GST_CAT_DEFAULT) >= GST_LEVEL_TRACE) {
    /* For debug purpose only. Prints candidates before NMS */
    DebugCandidates ctx;
    ctx.start = 0;
    ctx.fields = 5;
    ctx.offset = offset;
    ctx.self = self;
    g_ptr_array_foreach (sel_candidates,
        gst_yolo_tensor_decoder_debug_print_candidate, &ctx);
  }

  /* Algorithm in part inspired by OpenCV NMSBoxes */
  candidates = (gfloat **) sel_candidates->pdata;
  for (gsize c = 0; c < sel_candidates->len; c++) {
    keep = TRUE;

    /* We only want to a NMS using IoU between candidates we've decided to
     * keep and the new one we considering to keep. selected array contain
     * the candidates we decided to keep and candidates[c] is the candidate
     * we're considering to keep or reject */
    for (gsize s = 0; s < selected->len && keep; s++) {
      iou = gst_yolo_tensor_decoder_iou (candidates[c], selected->pdata[s],
          offsets, &bb1, &bb2);
      keep = iou <= self->iou_thresh;
    }

    if (keep) {
      candidate = sel_candidates->pdata[c];
      if (selected->len == 0) {
        /* The first bounding-box always get in as there's no others bbox
         * to filter on based on IoU */
        gst_yolo_tensor_decoder_convert_bbox (candidate, offsets, &bb1);
      }

      g_ptr_array_add (selected, candidate);

      if (self->labels) {
        if (candidate[c_range.start] <= -1.0) {
          /* Max class is not the first one and `candidate[c_range.start]`
           * contain -offset to the class with maximum confidence */
          max_class_offset = (gsize) (-candidate[c_range.start]);
          confid = candidate[max_class_offset];

          /* Set overwritten confidence to 0 to avoid incorrect interpretation */
          candidate[c_range.start] = 0.0;
          class_index = (max_class_offset - c_range.start) / c_range.step;
        } else {
          confid = candidate[c_range.start];
          class_index = 0;
        }

        if (class_index < self->labels->len)
          class_quark = g_array_index (self->labels, GQuark, class_index);
      }

      /* We add the analytics-objectdetection-meta to the buffer. Since
       * there's only one class the class confidence level is set to -1.0
       * as it's deemed not important. */
      gst_analytics_relation_meta_add_od_mtd (rmeta, class_quark,
          bb1.x, bb1.y, bb1.w, bb1.h, confid, &od_mtd);
      g_array_append_val (self->od_mtds, od_mtd);
      gsize offset_pos = candidate - (gfloat *) map_info_masks.data;
      g_hash_table_insert (self->candidate_offsets,
          GUINT_TO_POINTER (od_mtd.id), GSIZE_TO_POINTER (offset_pos));

      /* If the maximum number of candidate selected is reached exit the
       * selection process. */
      if (selected->len >= self->max_detection) {
        break;
      }
    }
  }

  GST_LOG_OBJECT (self, "Selected count: %u", selected->len);

  if (gst_debug_category_get_threshold (GST_CAT_DEFAULT) >= GST_LEVEL_TRACE) {
    DebugCandidates ctx;
    /* For debug purpose only. Prints candidates after NMS */
    ctx.start = 0;
    ctx.fields = 5;
    ctx.offset = offset;
    ctx.self = self;
    g_ptr_array_foreach (selected,
        gst_yolo_tensor_decoder_debug_print_candidate, &ctx);
  }

  /* We unmap the memory */
  gst_buffer_unmap (masks_tensor->data, &map_info_masks);
}
