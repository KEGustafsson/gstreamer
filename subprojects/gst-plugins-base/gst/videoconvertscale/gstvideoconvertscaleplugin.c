/* GStreamer
 * Copyright (C) <1999> Erik Walthinsen <omega@cse.ogi.edu>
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

/**
 * plugin-videoconvertscale:
 *
 * Since: 1.22
 */

#include "gstvideoscale.h"
#include "gstvideoconvert.h"
#include "gstvideoconvertscale.h"

static void
plugin_deinit (gpointer data)
{
  GstVideoConvertScaleClass *klass;

  klass =
      GST_VIDEO_CONVERT_SCALE_CLASS (g_type_class_peek
      (gst_video_convert_scale_get_type ()));
  if (!klass)
    return;

  g_mutex_lock (&klass->task_pool_lock);
  if (klass->global_task_pool) {
    GST_INFO ("Shutting down global task pool for videoconvertscale");
    gst_task_pool_cleanup (klass->global_task_pool);
    gst_clear_object (&klass->global_task_pool);
  }
  g_mutex_unlock (&klass->task_pool_lock);
  g_mutex_clear (&klass->task_pool_lock);
}

static gboolean
plugin_init (GstPlugin * plugin)
{
  if (!GST_ELEMENT_REGISTER (videoscale, plugin))
    return FALSE;

  if (!GST_ELEMENT_REGISTER (videoconvert, plugin))
    return FALSE;

  if (!GST_ELEMENT_REGISTER (videoconvertscale, plugin))
    return FALSE;

  g_object_set_data_full (G_OBJECT (plugin),
      "plugin-videoconvertscale-shutdown", (gpointer) "shutdown-data",
      (GDestroyNotify) plugin_deinit);

  return TRUE;
}

GST_PLUGIN_DEFINE (GST_VERSION_MAJOR,
    GST_VERSION_MINOR,
    videoconvertscale,
    "Convert video colorspaces and resizes video frames",
    plugin_init, VERSION, GST_LICENSE, GST_PACKAGE_NAME, GST_PACKAGE_ORIGIN)
