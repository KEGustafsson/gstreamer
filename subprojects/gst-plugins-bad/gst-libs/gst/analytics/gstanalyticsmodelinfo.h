#include <glib.h>
#include <gst/analytics/analytics.h>

#pragma once

G_BEGIN_DECLS

GKeyFile *
gst_analytics_modelinfo_load (const gchar *model_filename);

gchar *
gst_analytics_modelinfo_get_id (GKeyFile *modelinfo, const gchar * group_name);

GQuark
gst_analytics_modelinfo_get_quark_id (GKeyFile *modelinfo, const gchar * group_name);

gboolean
gst_analytics_modelinfo_validate (GKeyFile *modelinfo, const gchar * group_name,
    GstTensorDataType data_type, gsize num_dims, const gsize * dims);

gchar *
gst_analytics_modelinfo_find_group_name_by_name (GKeyFile *modelinfo, const char *name);

gchar *
gst_analytics_modelinfo_find_group_name_by_index (GKeyFile *modelinfo, gsize index);

G_END_DECLS