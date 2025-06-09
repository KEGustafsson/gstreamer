/* GStreamer
 * Copyright (C) 2024 Intel Corporation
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
#include <gst/analytics/gstanalyticsclassificationmtd.h>
#include <gst/analytics/gstanalyticsmeta.h>

G_BEGIN_DECLS
/**
 * GstAnalyticsKeypointMtd:
 * @id: Instance identifier.
 * @meta: Instance of #GstAnalyticsRelationMeta where the analysis-metadata
 * identified by @id is stored.
 *
 * Handle to #GstAnalyticsKeypoint data structure.
 * This type is generally expected to be allocated on the stack.
 *
 * Since: 1.26
 */
typedef struct _GstAnalyticsMtd GstAnalyticsKeypointMtd;

/**
 * GstAnalyticsKeypoint:
 * @x: zero-based absolute x pixel coordinate of a keypoint relative to image upper-left corner.
 * @y: zero-based absolute y pixel coordinate of a keypoint relative to image upper-left corner.
 * @z: normalized depth coordinate of a keypoint, relative to keypoint group center (use 0.0f for 2D keypoints).
 * @v: visibility of a kepoint, normalized <0.0f - not visible, 1.0f - fully visible>.
 * */
typedef struct
{
  guint x;
  guint y;
  gfloat z;
  gfloat v;
} GstAnalyticsKeypoint;

GST_ANALYTICS_META_API
GstAnalyticsMtdType gst_analytics_keypoint_mtd_get_mtd_type (void);

GST_ANALYTICS_META_API
gboolean gst_analytics_keypoint_mtd_get (const GstAnalyticsKeypointMtd *
    handle, GstAnalyticsKeypoint * keypoint);

GST_ANALYTICS_META_API
gboolean
gst_analytics_relation_meta_add_keypoint_mtd (GstAnalyticsRelationMeta *
    instance, const GstAnalyticsKeypoint * keypoint,
    GstAnalyticsKeypointMtd * keypoint_mtd);

/**
 * GstAnalyticsKeypointSkeletonMtd:
 * @id: Instance identifier.
 * @meta: Instance of #GstAnalyticsRelationMeta where the analysis-metadata
 * identified by @id is stored.
 *
 * Handle containing data required to use gst_analytics_keypoint_skeleton_mtd APIs.
 * This type is generally expected to be allocated on the stack.
 *
 * Since: 1.26
 */
typedef struct _GstAnalyticsMtd GstAnalyticsKeypointSkeletonMtd;

/**
 * GstAnalyticsKeypointPair:
 * @kp1: index of the first keypoint in a skeleton link.
 * @kp2: index of the second keypoint in a skeleton link.
 *
 * A pair of keypoints linked in a skeleton.
 * */
typedef struct
{
  guint kp1;
  guint kp2;
} GstAnalyticsKeypointPair;

GST_ANALYTICS_META_API
GstAnalyticsMtdType gst_analytics_keypoint_skeleton_mtd_get_mtd_type (void);

GST_ANALYTICS_META_API
gsize gst_analytics_keypoint_skeleton_mtd_get_count (const
    GstAnalyticsKeypointSkeletonMtd * handle);

GST_ANALYTICS_META_API
gboolean gst_analytics_keypoint_skeleton_mtd_get (const
    GstAnalyticsKeypointSkeletonMtd * handle,
    GstAnalyticsKeypointPair * segment, gsize index);

GST_ANALYTICS_META_API
gboolean
gst_analytics_relation_meta_add_keypoint_skeleton_mtd (GstAnalyticsRelationMeta
    * instance, const gsize skeleton_count,
    const GstAnalyticsKeypointPair * skeletons,
    GstAnalyticsKeypointSkeletonMtd * keypoint_skeleton_mtd);

/**
 * GstAnalyticsKeypointGroupMtd:
 * @id: Instance identifier.
 * @meta: Instance of #GstAnalyticsRelationMeta where the analysis-metadata
 * identified by @id is stored.
 *
 * Handle containing data required to use gst_analytics_keypointgroup_mtd APIs.
 * This type is generally expected to be allocated on the stack.
 *
 * Since: 1.26
 */
typedef struct _GstAnalyticsMtd GstAnalyticsKeypointGroupMtd;

GST_ANALYTICS_META_API
GstAnalyticsMtdType gst_analytics_keypointgroup_mtd_get_mtd_type (void);

GST_ANALYTICS_META_API
gsize gst_analytics_keypointgroup_mtd_get_count (const
    GstAnalyticsKeypointGroupMtd * handle);

GST_ANALYTICS_META_API
gboolean gst_analytics_keypointgroup_mtd_get_keypoint_mtd (const
    GstAnalyticsKeypointGroupMtd * handle,
    GstAnalyticsKeypointMtd * keypoint_mtd, gsize index);

GST_ANALYTICS_META_API
gboolean
gst_analytics_relation_meta_add_keypointgroup_mtd (GstAnalyticsRelationMeta *
    instance, const gsize keypoint_count,
    const GstAnalyticsKeypointMtd * keypoints,
    GstAnalyticsKeypointGroupMtd * keypoints_mtd);

GST_ANALYTICS_META_API
gboolean
gst_analytics_relation_meta_set_keypointgroup_relations
    (GstAnalyticsRelationMeta * instance,
    GstAnalyticsKeypointGroupMtd * keypoint_group,
    GstAnalyticsClsMtd * keypoint_names,
    GstAnalyticsKeypointSkeletonMtd * keypoint_skeleton);

G_END_DECLS
#endif // __gst_analytics_keypointgroup_MTD__
