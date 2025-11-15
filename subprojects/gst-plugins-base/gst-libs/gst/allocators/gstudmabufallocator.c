/* GStreamer udmabuf allocator
 *
 * Copyright (C) 2025 Collabora Ltd.
 * Author: Robert Mader <robert.mader@collabora.com>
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
 * SECTION:gstudmabufallocator
 * @title: GstUdmabufAllocator
 * @short_description: Allocator for virtual memory backed dmabufs
 * @see_also: #GstMemory and #GstDmaBufAllocator
 *
 * This is a subclass of #GstDmaBufAllocator that implements the
 * gst_allocator_alloc() method using `memfd_create()` and `UDMABUF_CREATE`.
 * Platforms not supporting that (most non-Linux) will always return %NULL.
 *
 * Note that this allocator has the %GST_ALLOCATOR_FLAG_CUSTOM_ALLOC flag set.
 *
 * Since: 1.28
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "gstudmabufallocator.h"

#include <linux/dma-buf.h>
#include <linux/udmabuf.h>
#include <sys/stat.h>

#include "gst/gst_private.h"

#ifdef HAVE_MEMFD_CREATE
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#endif

struct _GstUdmabufAllocator
{
  GstDmaBufAllocator parent;

  GstMemoryCopyFunction fallback_copy;
  int udmabuf_dev_fd;
};

GST_DEBUG_CATEGORY_STATIC (gst_udmabuf_allocator_debug);
#define GST_CAT_DEFAULT gst_udmabuf_allocator_debug

#define parent_class gst_udmabuf_allocator_parent_class
G_DEFINE_TYPE_WITH_CODE (GstUdmabufAllocator, gst_udmabuf_allocator,
    GST_TYPE_DMABUF_ALLOCATOR,
    GST_DEBUG_CATEGORY_INIT (gst_udmabuf_allocator_debug, "udmabuf-allocator",
        0, "udmabuf allocator");
    );

struct _GstUdmabufVideoPool
{
  GstVideoBufferPool parent;
  GMainContext *context;
  GMainLoop *loop;
  GThread *thread;
};

GST_DEBUG_CATEGORY_STATIC (gst_udmabuf_video_pool_debug);

G_DEFINE_TYPE_WITH_CODE (GstUdmabufVideoPool, gst_udmabuf_video_pool,
    GST_TYPE_VIDEO_BUFFER_POOL,
    GST_DEBUG_CATEGORY_INIT (gst_udmabuf_video_pool_debug, "udmabuf-video-pool",
        0, "udmabuf video pool");
    );

static GstMemory *
gst_udmabuf_allocator_alloc (GstAllocator * allocator, gsize size,
    GstAllocationParams * params)
{
#ifdef HAVE_MEMFD_CREATE
  GstUdmabufAllocator *self = GST_UDMABUF_ALLOCATOR (allocator);
  struct udmabuf_create create;
  int fd, ufd;
  GstMemory *mem;
  GstMapInfo info;
  gsize maxsize;

  maxsize = size + params->prefix + params->padding;
  if (!g_size_checked_add (&maxsize, maxsize, params->align)) {
    GST_ERROR_OBJECT (self, "Requested buffer size too big");
    return NULL;
  }
  maxsize &= ~params->align;

#ifdef HAVE_GETPAGESIZE
  gsize pagesizemask = getpagesize () - 1;
  if (!g_size_checked_add (&maxsize, maxsize, pagesizemask)) {
    GST_ERROR_OBJECT (self, "Requested buffer size too big");
    return NULL;
  }
  maxsize &= ~pagesizemask;
#endif

  fd = memfd_create ("gst-udmabuf", MFD_CLOEXEC | MFD_ALLOW_SEALING);
  if (fd < 0) {
    GST_ERROR_OBJECT (self, "memfd_create() failed: %s", strerror (errno));
    return NULL;
  }

  if (ftruncate (fd, maxsize) < 0) {
    GST_ERROR_OBJECT (self, "ftruncate failed: %s", strerror (errno));
    close (fd);
    return NULL;
  }

  if (fcntl (fd, F_ADD_SEALS, F_SEAL_SHRINK) < 0) {
    GST_ERROR_OBJECT (self, "adding seals failed: %s", strerror (errno));
    close (fd);
    return NULL;
  }

  create.memfd = fd;
  create.flags = UDMABUF_FLAGS_CLOEXEC;
  create.offset = 0;
  create.size = maxsize;

  ufd = ioctl (self->udmabuf_dev_fd, UDMABUF_CREATE, &create);
  if (ufd < 0) {
    GST_ERROR_OBJECT (self, "creating udmabuf failed: %s", strerror (errno));
    close (fd);
    return NULL;
  }
  /* The underlying memfd is kept as as a reference in the kernel. */
  close (fd);

  mem = gst_dmabuf_allocator_alloc_with_flags (allocator, ufd, maxsize,
      GST_FD_MEMORY_FLAG_KEEP_MAPPED);
  if (G_UNLIKELY (!mem)) {
    GST_ERROR_OBJECT (self, "allocation failed");
    close (ufd);
    return NULL;
  }

  /* We use GST_FD_MEMORY_FLAG_KEEP_MAPPED, so make sure the first map is RW. */
  if (!gst_memory_map (mem, &info, GST_MAP_READWRITE)) {
    GST_ERROR_OBJECT (self, "map failed");
    gst_memory_unref (mem);
    return NULL;
  }
  gst_memory_unmap (mem, &info);

  mem->align = params->align;
  mem->maxsize = maxsize;
  mem->offset = params->prefix;
  mem->size = size;

  GST_CAT_DEBUG (GST_CAT_PERFORMANCE,
      "alloc %" G_GSIZE_FORMAT " memory %p", mem->size, mem);

  return mem;
#else
  return NULL;
#endif
}

static GstMemory *
gst_udmabuf_mem_copy (GstMemory * mem, gssize offset, gsize size)
{
  GstUdmabufAllocator *self = GST_UDMABUF_ALLOCATOR (mem->allocator);
  GstAllocationParams params = { 0 };
  GstMemory *copy;
  GstMapInfo info_mem;
  GstMapInfo info_copy;

  /* non-zero offset or different size is not supported */
  if (offset != 0 || (size != -1 && (gsize) size != mem->size)) {
    GST_DEBUG_OBJECT (self, "Different size/offset, try fallback copy");
    return self->fallback_copy (mem, offset, size);
  }

  if (!gst_memory_map (mem, &info_mem, GST_MAP_READ)) {
    GST_WARNING_OBJECT (self, "Failed to map memory, try fallback copy");
    return self->fallback_copy (mem, offset, size);
  }

  params.align = mem->align;
  params.prefix = mem->offset;
  params.padding = mem->maxsize - (mem->offset + mem->size);

  copy =
      gst_udmabuf_allocator_alloc (GST_ALLOCATOR_CAST (self), mem->size,
      &params);
  if (!copy) {
    GST_WARNING_OBJECT (self, "Failed to allocate memory, try fallback copy");
    gst_memory_unmap (mem, &info_mem);
    return self->fallback_copy (mem, offset, size);
  }

  if (!gst_memory_map (copy, &info_copy, GST_MAP_WRITE)) {
    GST_WARNING_OBJECT (self,
        "Failed to map memory of copied buffer, try fallback copy");
    gst_memory_unmap (mem, &info_mem);
    gst_memory_unref (copy);
    return self->fallback_copy (mem, offset, size);
  }

  memcpy (info_copy.data, info_mem.data, mem->size);

  gst_memory_unmap (mem, &info_mem);
  gst_memory_unmap (copy, &info_copy);

  GST_CAT_DEBUG (GST_CAT_PERFORMANCE,
      "memcpy %" G_GSIZE_FORMAT " memory %p -> %p", mem->size, mem, copy);

  return copy;
}

static void
gst_udmabuf_allocator_finalize (GObject * obj)
{
  GstUdmabufAllocator *self = GST_UDMABUF_ALLOCATOR (obj);

  if (self->udmabuf_dev_fd != -1) {
    close (self->udmabuf_dev_fd);
    self->udmabuf_dev_fd = -1;
  }

  G_OBJECT_CLASS (parent_class)->finalize (obj);
}

static void
gst_udmabuf_allocator_class_init (GstUdmabufAllocatorClass * klass)
{
  GstAllocatorClass *alloc_class = (GstAllocatorClass *) klass;
  GObjectClass *gobject_class = G_OBJECT_CLASS (klass);

  alloc_class->alloc = GST_DEBUG_FUNCPTR (gst_udmabuf_allocator_alloc);
  gobject_class->finalize = GST_DEBUG_FUNCPTR (gst_udmabuf_allocator_finalize);
}

static void
gst_udmabuf_allocator_init (GstUdmabufAllocator * self)
{
  GstAllocator *alloc = GST_ALLOCATOR_CAST (self);

  GST_OBJECT_FLAG_SET (self, GST_ALLOCATOR_FLAG_CUSTOM_ALLOC);

  alloc->mem_type = GST_ALLOCATOR_UDMABUF;
  self->fallback_copy = alloc->mem_copy;
  alloc->mem_copy = (GstMemoryCopyFunction) gst_udmabuf_mem_copy;

  self->udmabuf_dev_fd = open ("/dev/udmabuf", O_RDWR | O_CLOEXEC, 0);
  if (self->udmabuf_dev_fd == -1)
    GST_WARNING
        ("Udmabuf allocator not available, can't open /dev/udmabuf: %s",
        strerror (errno));
}

/**
 * gst_udmabuf_allocator_init_once:
 *
 * Register a #GstUdmabufAllocator using gst_allocator_register() with the name
 * %GST_ALLOCATOR_UDMABUF. This is no-op after the first call.
 *
 * Since: 1.28
 */
void
gst_udmabuf_allocator_init_once (void)
{
#if defined(HAVE_MEMFD_CREATE)
  static gsize _init = 0;

  if (g_once_init_enter (&_init)) {
    GstUdmabufAllocator *alloc;

    alloc =
        (GstUdmabufAllocator *) g_object_new (GST_TYPE_UDMABUF_ALLOCATOR, NULL);
    gst_object_ref_sink (alloc);

    if (alloc->udmabuf_dev_fd != -1)
      gst_allocator_register (GST_ALLOCATOR_UDMABUF, GST_ALLOCATOR (alloc));
    else
      gst_object_unref (alloc);

    g_once_init_leave (&_init, 1);
  }
#endif
}

typedef struct _DmaBufSource
{
  GSource base;

  GstUdmabufVideoPool *pool;
  GstBuffer *buffer;

  gint mem_fds[16 /* GST_BUFFER_MEM_MAX */ ];
  gpointer fd_tags[16 /* GST_BUFFER_MEM_MAX */ ];
} DmaBufSource;

static gboolean
dma_buf_fd_readable (gint fd)
{
  GPollFD poll_fd;

  poll_fd.fd = fd;
  poll_fd.events = G_IO_IN;
  poll_fd.revents = 0;

  if (!g_poll (&poll_fd, 1, 0))
    return FALSE;

  return (poll_fd.revents & (G_IO_IN | G_IO_NVAL)) != 0;
}

static int
get_sync_file (gint fd)
{
  struct dma_buf_export_sync_file sync_file_in_out = {
    .flags = DMA_BUF_SYNC_WRITE,
    .fd = -1
  };
  gint ret;

  do {
    ret = ioctl (fd, DMA_BUF_IOCTL_EXPORT_SYNC_FILE, &sync_file_in_out);
  } while (ret == -1 && errno == EINTR);

  if (ret == 0)
    return sync_file_in_out.fd;

  return -1;
}

static gboolean
dma_buf_source_dispatch (GSource * base,
    GSourceFunc callback, gpointer user_data)
{
  DmaBufSource *source = (DmaBufSource *) base;
  GstUdmabufVideoPool *self = GST_UDMABUF_VIDEO_POOL (source->pool);
  gboolean ready;

  GST_DEBUG_OBJECT (self, "Dispatch source for buffer %p", source->buffer);

  ready = TRUE;

  for (gint i = 0; i < 16 /* GST_BUFFER_MEM_MAX */ ; i++) {
    if (!source->fd_tags[i])
      continue;

    if (!dma_buf_fd_readable (source->mem_fds[i])) {
      GST_DEBUG_OBJECT (self, "Buffer %p not ready, sync file: %d",
          source->buffer, source->mem_fds[i]);
      ready = FALSE;
      continue;
    }

    close (source->mem_fds[i]);
    g_source_remove_unix_fd (base, source->fd_tags[i]);
    source->fd_tags[i] = NULL;
  }

  if (!ready)
    return G_SOURCE_CONTINUE;

  GST_DEBUG_OBJECT (self, "Releasing buffer %p from source, pool %p",
      source->buffer, self);
  ((GstBufferPoolClass *)
      gst_udmabuf_video_pool_parent_class)->release_buffer (GST_BUFFER_POOL_CAST
      (self), source->buffer);
  g_source_unref (base);

  return G_SOURCE_REMOVE;
}

static GSourceFuncs dma_buf_source_funcs = {
  .dispatch = dma_buf_source_dispatch
};

static gpointer
dmabuf_source_thread (gpointer data)
{
  GstUdmabufVideoPool *self = data;
  GMainContext *context = NULL;
  GMainLoop *loop = NULL;

  GST_OBJECT_LOCK (self);
  if (self->context)
    context = g_main_context_ref (self->context);
  if (self->loop)
    loop = g_main_loop_ref (self->loop);

  if (context == NULL || loop == NULL) {
    g_clear_pointer (&loop, g_main_loop_unref);
    g_clear_pointer (&context, g_main_context_unref);
    GST_OBJECT_UNLOCK (self);
    return NULL;
  }
  GST_OBJECT_UNLOCK (self);

  g_main_context_push_thread_default (context);

  GST_DEBUG_OBJECT (self, "Running main loop");
  g_main_loop_run (loop);
  g_main_loop_unref (loop);
  g_main_context_unref (context);

  gst_object_unref (self);

  return NULL;
}

static gboolean
gst_udmabuf_video_pool_start (GstBufferPool * pool)
{
  GstUdmabufVideoPool *self = GST_UDMABUF_VIDEO_POOL (pool);

  GST_OBJECT_LOCK (self);
  GST_DEBUG_OBJECT (self, "Starting main loop");
  g_assert (self->context == NULL);

  self->context = g_main_context_new ();
  self->loop = g_main_loop_new (self->context, FALSE);

  self->thread = g_thread_new ("udmabuf-pool-source-loop", dmabuf_source_thread,
      g_object_ref (self));

  GST_OBJECT_UNLOCK (self);

  return ((GstBufferPoolClass *)
      gst_udmabuf_video_pool_parent_class)->start (pool);
}

static gboolean
gst_udmabuf_video_pool_stop (GstBufferPool * pool)
{
  GstUdmabufVideoPool *self = GST_UDMABUF_VIDEO_POOL (pool);
  GMainContext *context;
  GMainLoop *loop;
  GSource *idle_stop_source;

  GST_OBJECT_LOCK (self);
  GST_DEBUG_OBJECT (self, "Stopping main loop");
  context = self->context;
  loop = self->loop;
  self->context = NULL;
  self->loop = NULL;
  GST_OBJECT_UNLOCK (self);

  if (!context || !loop) {
    g_clear_pointer (&loop, g_main_loop_unref);
    g_clear_pointer (&context, g_main_context_unref);
    goto out;
  }

  idle_stop_source = g_idle_source_new ();
  g_source_set_callback (idle_stop_source, (GSourceFunc) g_main_loop_quit, loop,
      NULL);
  g_source_attach (idle_stop_source, context);
  g_source_unref (idle_stop_source);

  g_thread_join (self->thread);
  self->thread = NULL;

  g_main_loop_unref (loop);
  g_main_context_unref (context);

out:
  return ((GstBufferPoolClass *)
      gst_udmabuf_video_pool_parent_class)->stop (pool);
}

static void
gst_udmabuf_video_pool_release_buffer (GstBufferPool * pool, GstBuffer * buffer)
{
  GstUdmabufVideoPool *self = GST_UDMABUF_VIDEO_POOL (pool);
  DmaBufSource *source = NULL;

  GST_DEBUG_OBJECT (self, "Buffer: %p", buffer);

  for (gint i = 0; i < gst_buffer_n_memory (buffer); i++) {
    GstMemory *mem;
    gint mem_fd, sync_file;

    mem = gst_buffer_peek_memory (buffer, i);
    if (!gst_is_dmabuf_memory (mem))
      continue;

    mem_fd = gst_dmabuf_memory_get_fd (mem);
    sync_file = get_sync_file (mem_fd);
    if (sync_file == -1) {
      GST_ERROR_OBJECT (self, "Exporting sync file failed");
      continue;
    }

    if (dma_buf_fd_readable (sync_file)) {
      GST_DEBUG_OBJECT (self, "Sync file readable");
      close (sync_file);
      continue;
    }

    if (!source) {
      GST_DEBUG_OBJECT (self, "Creating source for buffer %p, pool %p", buffer,
          self);
      source =
          (DmaBufSource *) g_source_new (&dma_buf_source_funcs,
          sizeof (*source));
      source->pool = self;
      source->buffer = buffer;
    }

    GST_DEBUG_OBJECT (self, "Adding sync file to source");
    source->mem_fds[i] = sync_file;
    source->fd_tags[i] =
        g_source_add_unix_fd (&source->base, sync_file, G_IO_IN);
  }

  if (source) {
    g_source_attach ((GSource *) source, self->context);
  } else {
    ((GstBufferPoolClass *)
        gst_udmabuf_video_pool_parent_class)->release_buffer (pool, buffer);
  }
}

static void
gst_udmabuf_video_pool_init (GstUdmabufVideoPool * self)
{
}

static void
gst_udmabuf_video_pool_class_init (GstUdmabufVideoPoolClass * klass)
{
  GstBufferPoolClass *pool_class = GST_BUFFER_POOL_CLASS (klass);

  pool_class->start = gst_udmabuf_video_pool_start;
  pool_class->stop = gst_udmabuf_video_pool_stop;
  pool_class->release_buffer = gst_udmabuf_video_pool_release_buffer;
}

/**
 * gst_udmabuf_video_pool_new:
 *
 * Create a new #GstUdmabufVideoPool instance.
 *
 * Returns: (transfer full): a #GstUdmabufVideoPool
 *
 * Since: 1.28
 */
GstBufferPool *
gst_udmabuf_video_pool_new (void)
{
  GstUdmabufVideoPool *self;

  self = g_object_new (GST_TYPE_UDMABUF_VIDEO_POOL, NULL);

  return GST_BUFFER_POOL_CAST (self);
}
