/* GStreamer
 * Copyright (C) 2024 Intel Corporation
 *  @author: Tomasz Janczak <tomasz.janczak@intel.com>
 *
 * gstanalyticskeypointsmtd.c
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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "gstanalyticskeypointsmtd.h"
#include <gst/video/video.h>

/**
 * SECTION:gstanalyticskeypointsmtd
 * @title: GstAnalyticsKeypointsMtd
 * @short_description: An analytics metadata for keypoints inside a #GstAnalyticsRelationMeta
 * @symbols:
 * - GstAnalyticsKeypointsMtd
 * @see_also: #GstAnalyticsMtd, #GstAnalyticsRelationMeta
 *
 * This type of metadata holds 2D or 3D keypoints, it is generally used in
 * relationship with another metadata type to enhance its content. For example,
 * it can enhance an object detection medatata from #GstAnalyticsODMtd metadata type.
 *
 * Since: 1.26
 */

typedef struct _GstAnalyticsKeypointsData GstAnalyticsKeypointsData;

struct _GstAnalyticsKeypointsData
{
  gsize keypoint_count;
  guint8 data[];                /* must be last */
};

static gboolean
gst_analytics_keypoints_mtd_meta_transform (GstBuffer * transbuf,
    GstAnalyticsMtd * transmtd, GstBuffer * buffer, GQuark type, gpointer data)
{
  (void) transbuf;
  (void) buffer;

  if (GST_VIDEO_META_TRANSFORM_IS_SCALE (type)) {
    GstVideoMetaTransform *trans = data;
    gint ow, oh, nw, nh;
    GstAnalyticsKeypointsData *keypoints_mtd_data;

    ow = GST_VIDEO_INFO_WIDTH (trans->in_info);
    nw = GST_VIDEO_INFO_WIDTH (trans->out_info);
    oh = GST_VIDEO_INFO_HEIGHT (trans->in_info);
    nh = GST_VIDEO_INFO_HEIGHT (trans->out_info);

    keypoints_mtd_data =
        gst_analytics_relation_meta_get_mtd_data (transmtd->meta, transmtd->id);
    GstKeypoint *keypoints = (GstKeypoint *) keypoints_mtd_data->data;

    for (gsize k = 0; k < keypoints_mtd_data->keypoint_count; k++) {
      keypoints[k].x = keypoints[k].x * nw / ow;
      keypoints[k].y = keypoints[k].y * nh / oh;
    }
  }

  return TRUE;
}

static const GstAnalyticsMtdImpl keypoints_impl =
    { "keypoints", gst_analytics_keypoints_mtd_meta_transform };

/**
 * gst_analytics_keypoints_mtd_get_mtd_type:
 *
 * Get an id identifying #GstAnalyticsMtd type.
 *
 * Returns: opaque id of #GstAnalyticsMtd type
 *
 * Since: 1.26
 */
GstAnalyticsMtdType
gst_analytics_keypoints_mtd_get_mtd_type (void)
{
  return (GstAnalyticsMtdType) & keypoints_impl;
}

/**
 * gst_analytics_keypoints_mtd_get_count:
 * @handle: instance handle
 *
 * Get number of keypoints
 * Returns: number of keypoints in this instance of keypoint metadata
 *
 * Since: 1.26
 */
gsize
gst_analytics_keypoints_mtd_get_count (const GstAnalyticsKeypointsMtd * handle)
{
  g_return_val_if_fail (handle, 0);
  g_return_val_if_fail (handle->meta != NULL, 0);
  GstAnalyticsKeypointsData *keypoints_mtd_data = (GstAnalyticsKeypointsData *)
      gst_analytics_relation_meta_get_mtd_data (handle->meta, handle->id);
  g_return_val_if_fail (keypoints_mtd_data != NULL, 0);
  return keypoints_mtd_data->keypoint_count;
}

/**
 * gst_analytics_keypoints_mtd_get_keypoint:
 * @handle: instance handle
 * @keypoint: keypoint data stored at @index
 * @index: keypoint index, must be < gst_analytics_keypoints_mtd_get_keypoints_count
 *
 * Get keypoint data  at @index
 * Returns: keypoints data, <0.0 if the call failed
 *
 * Since: 1.26
 */
gboolean
gst_analytics_keypoints_mtd_get_keypoint (const GstAnalyticsKeypointsMtd *
    handle, GstKeypoint * keypoint, gsize index)
{
  g_return_val_if_fail (handle, -1.0);
  g_return_val_if_fail (handle->meta != NULL, -1.0);
  GstAnalyticsKeypointsData *keypoints_mtd_data = (GstAnalyticsKeypointsData *)
      gst_analytics_relation_meta_get_mtd_data (handle->meta, handle->id);
  g_return_val_if_fail (keypoints_mtd_data != NULL, -1.0);
  g_return_val_if_fail (keypoints_mtd_data->keypoint_count > index, -1.0);

  GstKeypoint *data = (GstKeypoint *) keypoints_mtd_data->data;
  keypoint->x = data[index].x;
  keypoint->y = data[index].y;
  keypoint->z = data[index].z;
  keypoint->v = data[index].v;

  return TRUE;
}

/**
 * gst_analytics_relation_meta_add_keypoints_mtd:
 * @instance: Instance of #GstAnalyticsRelationMeta where to add classification instance
 * @keypoint_count: number of keypoints to add
 * @keypoints: (array of keypoint_count): keypoint data
 * @keypoint_mtd: (out) (not nullable): Handle updated to newly added keypoint meta.
 *
 * Add analytic keypoint metadata to @instance.
 * Returns: Added successfully
 *
 * Since: 1.26
 */
gboolean
gst_analytics_relation_meta_add_keypoints_mtd (GstAnalyticsRelationMeta *
    instance, const gsize keypoint_count, const GstKeypoint * keypoints,
    GstAnalyticsKeypointsMtd * keypoints_mtd)
{
  g_return_val_if_fail (instance, FALSE);
  g_return_val_if_fail (keypoints != NULL, FALSE);

  gsize data_size = sizeof (GstKeypoint) * keypoint_count;
  gsize size = sizeof (GstAnalyticsKeypointsData) + data_size;

  GstAnalyticsKeypointsData *keypoints_mtd_data = (GstAnalyticsKeypointsData *)
      gst_analytics_relation_meta_add_mtd (instance, &keypoints_impl, size,
      keypoints_mtd);

  // fill in keypoint positions, confidence levels and skeletons
  keypoints_mtd_data->keypoint_count = keypoint_count;
  memcpy (keypoints_mtd_data->data, keypoints,
      keypoint_count * sizeof (GstKeypoint));

  return keypoints_mtd_data != NULL;
}

/**
 * SECTION:gstanalyticskeypointsinfomtd
 * @title: GstAnalyticskeypointsInfoMtd
 * @short_description: An analytics metadata for keypoint names and skeleton defintion of #GstAnalyticsRelationMeta
 * @symbols:
 * - GstAnalyticsKeyiontsInfoMtd
 * @see_also: #GstAnalyticsMtd, #GstAnalyticsRelationMeta
 *
 * This type of metadata holds keypoint names and skeleton relation between keypoints,
 * it is used in relationship with keypoints metadata type to describe its content.
 *
 * Since: 1.26
 */

static const GstAnalyticsMtdImpl keypoints_info_impl =
    { "keypoints_info", NULL };

typedef struct _GstAnalyticsKeypointInfoData GstAnalyticsKeypointsInfoData;

struct _GstAnalyticsKeypointInfoData
{
  gsize names_count;
  gsize skeleton_count;
  guint8 data[];                /* must be last, keypoint names + skeletons */
};

/**
 * gst_analytics_keypoints_info_mtd_get_mtd_type:
 *
 * Get an id identifying #GstAnalyticsInfoMtd type.
 *
 * Returns: opaque id of #GstAnalyticsInfoMtd type
 *
 * Since: 1.26
 */
GstAnalyticsMtdType
gst_analytics_keypoints_info_mtd_get_mtd_type (void)
{
  return (GstAnalyticsMtdType) & keypoints_info_impl;
}

/**
 * gst_analytics_keypoints_info_mtd_get_names_count:
 * @handle: instance handle
 *
 * Get number of keypoint names
 * Returns: number of keypoint names in this instance of keypoint info
 *
 * Since: 1.26
 */
gsize
gst_analytics_keypoints_info_mtd_get_name_count (const
    GstAnalyticsKeypointsInfoMtd * handle)
{
  g_return_val_if_fail (handle, 0);
  g_return_val_if_fail (handle->meta != NULL, 0);
  GstAnalyticsKeypointsInfoData *keypoints_info_mtd_data =
      (GstAnalyticsKeypointsInfoData *)
      gst_analytics_relation_meta_get_mtd_data (handle->meta, handle->id);
  g_return_val_if_fail (keypoints_info_mtd_data != NULL, 0);
  return keypoints_info_mtd_data->names_count;
}

/**
 * gst_analytics_keypoints_info_mtd_get_skeleton_count:
 * @handle: instance handle
 *
 * Get number of skeleton links
 * Returns: number of skeleton links in this instance of keypoint info
 *
 * Since: 1.26
 */
gsize
gst_analytics_keypoints_info_mtd_get_skeleton_count (const
    GstAnalyticsKeypointsInfoMtd * handle)
{
  g_return_val_if_fail (handle, 0);
  g_return_val_if_fail (handle->meta != NULL, 0);
  GstAnalyticsKeypointsInfoData *keypoints_info_mtd_data =
      (GstAnalyticsKeypointsInfoData *)
      gst_analytics_relation_meta_get_mtd_data (handle->meta, handle->id);
  g_return_val_if_fail (keypoints_info_mtd_data != NULL, 0);
  return keypoints_info_mtd_data->skeleton_count;
}

/**
 * gst_analytics_keypoints_info_mtd_get_name:
 * @handle: Instance handle
 * @index: Keypoint index, must be < gst_analytics_keypoints_info_mtd_get_names_count
 * Get quark of the keypoint at @index
 * Returns: Quark (name) of keypoint at @index
 *
 * Since: 1.26
 */
GQuark
gst_analytics_keypoints_info_mtd_get_name (const GstAnalyticsKeypointsInfoMtd *
    handle, gsize index)
{
  g_return_val_if_fail (handle, 0);
  g_return_val_if_fail (handle->meta != NULL, 0);
  GstAnalyticsKeypointsInfoData *keypoints_info_mtd_data =
      (GstAnalyticsKeypointsInfoData *)
      gst_analytics_relation_meta_get_mtd_data (handle->meta, handle->id);
  g_return_val_if_fail (keypoints_info_mtd_data != NULL, 0);
  g_return_val_if_fail (keypoints_info_mtd_data->names_count > index, 0);

  GQuark *keypoint_names = (GQuark *) keypoints_info_mtd_data->data;
  return keypoint_names[index];
}

/**
 * gst_analytics_keypoints_info_mtd_get_skeleton:
 * @handle: instance handle
 * @skeleton: a pair of keypoint indices representing a skeleton link
 * @index: skeleton link index, must be < gst_analytics_keypoints_info_mtd_get_skeleton_count
 *
 * Get pair of keypoint indices for a skeleton link at @index
 * Returns: keypoints pair for skeleton @index, <0.0 if the call failed
 *
 * Since: 1.26
 */
gboolean
gst_analytics_keypoints_info_mtd_get_skeleton (const
    GstAnalyticsKeypointsInfoMtd * handle, GstKeypointPair * skeleton,
    gsize index)
{
  g_return_val_if_fail (handle, -1.0);
  g_return_val_if_fail (handle->meta != NULL, -1.0);
  GstAnalyticsKeypointsInfoData *keypoints_info_mtd_data =
      (GstAnalyticsKeypointsInfoData *)
      gst_analytics_relation_meta_get_mtd_data (handle->meta, handle->id);
  g_return_val_if_fail (keypoints_info_mtd_data != NULL, -1.0);
  g_return_val_if_fail (keypoints_info_mtd_data->skeleton_count > index, -1.0);

  GstKeypointPair *skeletons =
      (GstKeypointPair *) ((GQuark *) keypoints_info_mtd_data->data +
      keypoints_info_mtd_data->names_count);

  skeleton->kp1 = skeletons[index].kp1;
  skeleton->kp2 = skeletons[index].kp2;

  return TRUE;
}

/**
 * gst_analytics_relation_meta_add_keypoints_info_mtd:
 * @instance: Instance of #GstAnalyticsRelationMeta where to add classification instance
 * @keypoint_count: number of keypoint names to add
 * @keypoint_count: (array of keypoint_count): keypoint names
 * @skeleton_count: number of skeleton segments that connect keypoints
 * @skeletons: (array of skeleton_count): keypoint pair indices representing skeleton segments,
 * null pointer if skeleton is not defined
 * example: < {0, 2}, {0, 5}, ...>
 * @keypoint_info_mtd: (out) (not nullable): Handle updated to newly added keypoint info.
 *
 * Add analytic keypoint metadata to @instance.
 * Returns: Added successfully
 *
 * Since: 1.26
 */
gboolean
gst_analytics_relation_meta_add_keypoints_info_mtd (GstAnalyticsRelationMeta *
    instance, const gsize names_count, const GQuark * names,
    const gsize skeleton_count, const GstKeypointPair * skeletons,
    GstAnalyticsKeypointsInfoMtd * keypoints_info_mtd)
{
  g_return_val_if_fail (instance, FALSE);
  g_return_val_if_fail (names != NULL, FALSE);

  gboolean has_skeletons = skeletons != NULL;

  gsize data_size = sizeof (GQuark) * names_count;
  gsize offset_skeletons = data_size;
  if (has_skeletons)
    data_size += sizeof (GstKeypointPair) * skeleton_count;

  gsize size = sizeof (GstAnalyticsKeypointsInfoData) + data_size;

  GstAnalyticsKeypointsInfoData *keypoints_info_mtd_data =
      (GstAnalyticsKeypointsInfoData *)
      gst_analytics_relation_meta_add_mtd (instance, &keypoints_info_impl, size,
      keypoints_info_mtd);

  if (keypoints_info_mtd_data) {
    keypoints_info_mtd_data->names_count = names_count;
    keypoints_info_mtd_data->skeleton_count =
        (has_skeletons) ? skeleton_count : 0;

    // fill in keypoint positions, confidence levels and skeletons
    memcpy (keypoints_info_mtd_data->data, names,
        names_count * sizeof (GQuark));

    if (has_skeletons)
      memcpy (keypoints_info_mtd_data->data + offset_skeletons, skeletons,
          skeleton_count * sizeof (GstKeypointPair));
  }
  return keypoints_info_mtd_data != NULL;
}
