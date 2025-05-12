/* GStreamer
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
#include <config.h>
#endif

#define GST_USE_UNSTABLE_API

#include <gst/app/gstappsrc.h>
#include <gst/cuda/gstcuda.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include <cuda_runtime.h>

#include <stdbool.h>
#include <stdio.h>

#define FPS 15
#define DURATION_S 10
#define NUM_FRAMES (FPS * DURATION_S)
#define WIDTH 1920
#define HEIGHT 1080

#define CUSTOM_META_NAME "GstCudaAppsrcTestMeta"

gpointer appsrc_thread_func(gpointer data);
bool check_cuda_result(CUresult result);
bool cuda_check_error(cudaError_t result);
void set_cuda_rbg_color(unsigned char *cuda_mem, size_t width, size_t height,
                        unsigned char red, unsigned char green,
                        unsigned char blue);

struct AppSrcData {
  GstElement *appsrc;
  GstCudaContext *cuda_context;
};

// Helper function to check CUDA DRIVER API results
bool check_cuda_result(CUresult result) {
  if (result != CUDA_SUCCESS) {
    const char *errorName;
    const char *errorString;

    CuGetErrorName(result, &errorName);
    CuGetErrorString(result, &errorString);

    gst_printerrln("CUDA Error: %s (%s)\n", errorName, errorString);
    return false;
  }
  return true;
}

// Helper function to check CUDA runtime API results
bool cuda_check_error(cudaError_t result) {
  if (result != cudaSuccess) {
    gst_printerrln("CUDA Error: %s\n", cudaGetErrorString(result));
    return false;
  }
  return true;
}

// Helper function to set a CUDA memory buffer to a solid color
void set_cuda_rbg_color(unsigned char *cuda_mem, size_t width, size_t height,
                        unsigned char red, unsigned char green,
                        unsigned char blue) {
  // To avoid a custom CUDA kernel (which would be faster for setting RGB
  // values), we'll just copy the same row of RGB values to all the rows of the
  // frame
  unsigned char *rgb_row = malloc(width * 3);
  if (!rgb_row) {
    gst_printerrln("Failed to allocate memory for rgb_row");
    return;
  }
  for (int i = 0; i < width; i++) {
    rgb_row[i * 3] = red;
    rgb_row[i * 3 + 1] = green;
    rgb_row[i * 3 + 2] = blue;
  }
  for (int y = 0; y < height; y++) {
    check_cuda_result(cudaMemcpy((void *)(cuda_mem + y * width * 3), rgb_row,
                                 width * 3, cudaMemcpyHostToDevice));
  }
  free(rgb_row);
}

// Bus callback function
static gboolean bus_callback(GstBus *bus, GstMessage *msg, gpointer data) {
  GMainLoop *loop = (GMainLoop *)data;
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
    gst_println("Received EOS message, stopping main loop");
    g_main_loop_quit(loop);
  }
  return TRUE;
}

// Function that runs in a separate thread and sends 3 seconds (15 FPS) of RED
// frames to the output
gpointer appsrc_thread_func(gpointer data) {
  struct AppSrcData *app_src_data = (struct AppSrcData *)data;
  GstAppSrc *appsrc = GST_APP_SRC(app_src_data->appsrc);
  GstCudaContext *cuda_context = app_src_data->cuda_context;

  // Clock PTS for the frames
  GstClockTime pts = 0;

  // Allocate some memory for the frame we will push to the appsrc (use cuda
  // runtime API). Memory here is not pitched, just simple contiguous RGB
  unsigned char *cuda_mem;
  size_t width = WIDTH;
  size_t height = HEIGHT;
  size_t cuda_mem_size = width * height * 3;
  if (!cuda_check_error(cudaMalloc((void **)&cuda_mem, cuda_mem_size))) {
    gst_printerrln("Failed to allocate CUDA memory");
    goto cleanup;
  }

  // Set frame to solid red
  set_cuda_rbg_color(cuda_mem, width, height, 0, 0, 255);

  // Setup appsrc caps
  char caps_str[256];
  snprintf(caps_str, sizeof(caps_str),
           "video/x-raw(memory:CUDAMemory),format=RGB,framerate=%d/1,width=%ld,"
           "height=%ld",
           FPS, width, height);
  GstCaps *caps = gst_caps_from_string(caps_str);
  gst_app_src_set_caps(appsrc, caps);
  gst_caps_unref(caps);

  // Consturct output VideoInfo object
  GstVideoInfo output_info;
  gst_video_info_set_format(&output_info, GST_VIDEO_FORMAT_RGB, width, height);

  for (int i = 0; i < NUM_FRAMES; i++) {
    // ALlocate a GStreamer cuda buffer
    GstMemory *mem =
        gst_cuda_allocator_alloc(NULL, cuda_context, NULL, &output_info);
    if (!mem) {
      gst_printerrln("Failed to allocate memory for conversion");
      return NULL;
    }
    GstCudaMemory *cmem = GST_CUDA_MEMORY_CAST(mem);
    GstVideoInfo *info = &cmem->info;

    GstBuffer *output_buf = gst_buffer_new();
    gst_buffer_append_memory(output_buf, mem);
    gst_buffer_add_video_meta_full(
        output_buf, GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_INFO_FORMAT(info),
        GST_VIDEO_INFO_WIDTH(info), GST_VIDEO_INFO_HEIGHT(info),
        GST_VIDEO_INFO_N_PLANES(info), info->offset, info->stride);

    // Map the memory for writing and copy the frame data to the buffer
    GstVideoFrame out_frame;
    if (!gst_video_frame_map(&out_frame, &output_info, output_buf,
                             (GstMapFlags)(GST_MAP_WRITE | GST_MAP_CUDA))) {
      gst_printerrln("Failed to map output buffer");
      return NULL;
    }

    // Copy the frame data to the buffer
    guint n_planes = GST_VIDEO_FRAME_N_PLANES(&out_frame);
    guint8 *pixels = GST_VIDEO_FRAME_PLANE_DATA(&out_frame, 0);
    guint stride = GST_VIDEO_FRAME_PLANE_STRIDE(&out_frame, 0);
    guint pixel_stride = GST_VIDEO_FRAME_COMP_PSTRIDE(&out_frame, 0);
    guint frame_width = GST_VIDEO_FRAME_COMP_WIDTH(&out_frame, 0);
    guint frame_height = GST_VIDEO_FRAME_COMP_HEIGHT(&out_frame, 0);
    guint src_stride = frame_width * pixel_stride;
    gst_println(
        "pushing frame: %d, stride: %d, pixel_stride: %d, n_planes: %d, "
        "frame_width: %d, frame_height: %d, src_stride: %d",
        i, stride, pixel_stride, n_planes, frame_width, frame_height,
        src_stride);
    check_cuda_result(cudaMemcpy2D(pixels, stride, cuda_mem, src_stride,
                                   src_stride, frame_height,
                                   cudaMemcpyDeviceToDevice));

    // Set the timestamp
    GST_BUFFER_PTS(output_buf) = pts;
    GST_BUFFER_DURATION(output_buf) =
        gst_util_uint64_scale_int(1, GST_SECOND, 15);
    pts += GST_BUFFER_DURATION(output_buf);

    // Push the buffer to the appsrc
    GstFlowReturn push_ret = gst_app_src_push_buffer(appsrc, output_buf);
    if (push_ret != GST_FLOW_OK) {
      gst_printerrln("Failed to push buffer to appsrc");
      return NULL;
    }

    // Clean up
    gst_video_frame_unmap(&out_frame);
  }

  // Send EOS to the appsrc
  gst_println("Pushing EOS to the appsrc");
  gst_app_src_end_of_stream(appsrc);
  return NULL;

cleanup:

  return NULL;
}

gint main(gint argc, gchar **argv) {
  GMainLoop *loop = NULL;
  GstElement *pipeline = NULL;
  const gchar *tags[] = {NULL};

  // Initialize GStreamer
  gst_init(&argc, &argv);

  if (!gst_cuda_load_library()) {
    gst_printerrln("Unable to initialize GstCUDA library");
    return 1;
  }

  /* Initialize CUDA and create device */
  if (!check_cuda_result(CuInit(0))) {
    gst_printerrln("cuInit failed");
    return 1;
  }

  int dev_cnt;
  if (!check_cuda_result(CuDeviceGetCount(&dev_cnt))) {
    gst_printerrln("No availiable CUDA device");
    return 1;
  }

  CUdevice cuda_dev;
  if (!check_cuda_result(CuDeviceGet(&cuda_dev, 0))) {
    gst_printerrln("Couldn't get CUDA device");
    return 1;
  }

  CUcontext cuda_ctx;
  if (!check_cuda_result(CuCtxCreate(&cuda_ctx, 0, cuda_dev))) {
    gst_printerrln("Couldn't create CUDA context");
    return 1;
  }

  // Wrap the CUDA context in a GStreamer CUDA context
  GstCudaContext *cuda_context =
      gst_cuda_context_new_wrapped(cuda_ctx, cuda_dev);

  // Create a main loop so we can get messages from the pipeline
  loop = g_main_loop_new(NULL, FALSE);

  // Register the custom meta
  gst_meta_register_custom(CUSTOM_META_NAME, tags, NULL, NULL, NULL);

  // Create the appsrc pipeline using parse_launch
  GError *error = NULL;
  pipeline = gst_parse_launch("appsrc name=src max-buffers=2 block=true "
                              "is-live=false do-timestamp=false ! "
                              "queue ! cudaconvert ! nvh264enc ! h264parse ! "
                              "mp4mux ! filesink location=output.mp4",
                              &error);

  if (!pipeline) {
    g_printerr("Failed to create pipeline: %s\n", error->message);
    g_clear_error(&error);
    return 1;
  }

  // Add a bus handler to stop the mainloop when the pipeline is EOS
  GstBus *bus = gst_element_get_bus(pipeline);
  gst_bus_add_watch(bus, bus_callback, loop);
  gst_object_unref(bus);

  // Get the appsrc element
  GstElement *appsrc = gst_bin_get_by_name(GST_BIN(pipeline), "src");

  // Create a thread to push frames to the appsrc
  struct AppSrcData app_src_data = {appsrc, cuda_context};
  g_thread_new("appsrc_thread", appsrc_thread_func, &app_src_data);

  // Start the pipeline
  GstStateChangeReturn sret =
      gst_element_set_state(pipeline, GST_STATE_PLAYING);
  if (sret == GST_STATE_CHANGE_FAILURE) {
    g_printerr("Pipeline did not transition to playing\n");
    return 1;
  }

  // Run the main loop (will stop when the thread sends EOS)
  gst_println("Starting main loop");
  g_main_loop_run(loop);

  // Set the pipeline to NULL state
  gst_element_set_state(pipeline, GST_STATE_NULL);

  // Clean up
  gst_object_unref(pipeline);
  g_main_loop_unref(loop);

  return 0;
}
