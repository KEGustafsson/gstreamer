/* GStreamer
 * Copyright (C) 2024 Intel Corporation
 *  @author: Tomasz Janczak <tomasz.janczak@intel.com>
 *
 * gstanalyticskeypointsmtd.h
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

#ifndef __GST_ANALYTICS_KEYPOINTS_MTD__
#define __GST_ANALYTICS_KEYPOINTS_MTD__

#include <gst/gst.h>
#include <gst/analytics/analytics-meta-prelude.h>
#include <gst/analytics/gstanalyticsmeta.h>

G_BEGIN_DECLS
/**
 * GstAnalyticsKeypointsMtd:
 * @id: Instance identifier.
 * @meta: Instance of #GstAnalyticsRelationMeta where the analysis-metadata
 * identified by @id is stored.
 *
 * Handle containing data required to use gst_analytics_keypoints_mtd APIs.
 * This type is generally expected to be allocated on the stack.
 *
 * Since: 1.26
 */
typedef struct _GstAnalyticsMtd GstAnalyticsKeypointsMtd;

/**
 * GstKeypoint:
 * @x: x coordinate of a keypoint, image domain.
 * @y: y coordinate of a keypoint, image domain.
 * @z: (3D only, use 0.0f for 2D) normalized depth coordinate of a keypoint.
 * @v: visibility of a kepoint, normalized <0.0f - not visible, 1.0f - fully visible>.
 * */
typedef struct
{
  gfloat x;                     // TODO -change to guint
  gfloat y;                     // TODO -change to guint
  gfloat z;
  gfloat v;
} GstKeypoint;

GST_ANALYTICS_META_API
GstAnalyticsMtdType gst_analytics_keypoints_mtd_get_mtd_type (void);

GST_ANALYTICS_META_API
gsize gst_analytics_keypoints_mtd_get_count (const GstAnalyticsKeypointsMtd
    * handle);

GST_ANALYTICS_META_API
gboolean gst_analytics_keypoints_mtd_get_keypoint (const
    GstAnalyticsKeypointsMtd * handle, GstKeypoint * keypoint, gsize index);

GST_ANALYTICS_META_API
gboolean
gst_analytics_relation_meta_add_keypoints_mtd (GstAnalyticsRelationMeta *
    instance, const gsize keypoint_count, const GstKeypoint * keypoints,
    GstAnalyticsKeypointsMtd * keypoints_mtd);

/**
 * GstAnalyticsKeypointsInfoMtd:
 * @id: Instance identifier.
 * @meta: Instance of #GstAnalyticsRelationMeta where the analysis-metadata
 * identified by @id is stored.
 *
 * Handle containing data required to use gst_analytics_keypoint_info_mtd APIs.
 * This type is generally expected to be allocated on the stack.
 *
 * Since: 1.26
 */
typedef struct _GstAnalyticsMtd GstAnalyticsKeypointsInfoMtd;

/**
 * GstKeypointPair:
 * @kp1: index of the first keypoint in a skeleton link.
 * @kp2: index of the second keypoint in a skeleton link.
 *
 * A pair of keypoints linked in a skeleton.
 * */
typedef struct
{
  guint kp1;
  guint kp2;
} GstKeypointPair;

GST_ANALYTICS_META_API
GstAnalyticsMtdType gst_analytics_keypoints_info_mtd_get_mtd_type (void);

GST_ANALYTICS_META_API
gsize gst_analytics_keypoints_info_mtd_get_name_count (const
    GstAnalyticsKeypointsInfoMtd * handle);

GST_ANALYTICS_META_API
gsize gst_analytics_keypoints_info_mtd_get_skeleton_count (const
    GstAnalyticsKeypointsInfoMtd * handle);

GST_ANALYTICS_META_API
GQuark gst_analytics_keypoints_info_mtd_get_name (const
    GstAnalyticsKeypointsInfoMtd * handle, gsize index);

GST_ANALYTICS_META_API
gboolean gst_analytics_keypoints_info_mtd_get_skeleton (const
    GstAnalyticsKeypointsInfoMtd * handle, GstKeypointPair * skeleton,
    gsize index);

GST_ANALYTICS_META_API
gboolean
gst_analytics_relation_meta_add_keypoints_info_mtd (GstAnalyticsRelationMeta *
    instance, const gsize keypoint_count, const GQuark * names,
    const gsize skeleton_count, const GstKeypointPair * skeletons,
    GstAnalyticsKeypointsInfoMtd * keypoints_info_mtd);

G_END_DECLS
#endif // __GST_ANALYTICS_KEYPOINTS_MTD__
