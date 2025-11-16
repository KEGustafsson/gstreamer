// SPDX-FileCopyrightText: 2025 L. E. Segovia <amy@centricular.com>
// SPDX-License-Identifier: BSD-3-Clause

/* Implementation is based on Xsimd's CPUID routine */
/* https://github.com/xtensor-stack/xsimd/blob/c8d69510cce459ab5d55b950d3a6d4f997d3c70f/include/xsimd/config/xsimd_cpuid.hpp */

/***************************************************************************
 * Copyright (c) Johan Mabille, Sylvain Corlay, Wolf Vollprecht and         *
 * Martin Renou                                                             *
 * Copyright (c) QuantStack                                                 *
 * Copyright (c) Serge Guelton                                              *
 *                                                                          *
 * Distributed under the terms of the BSD 3-Clause License.                 *
 *                                                                          *
 * The full license is in the file LICENSE, distributed with this software. *
 ****************************************************************************/

#ifndef __GST_CPUID_H__
#define __GST_CPUID_H__

#include <gst/gstconfig.h>
#include <glib.h>
#include <stdbool.h>

G_BEGIN_DECLS

#if defined(__x86_64__) || defined(__i386__) || defined(_M_AMD64) || defined(_M_IX86)
#define GST_CPUID_CHECK_X86 1
#elif defined(__aarch64__) || defined(_M_ARM64) || defined(__ARM_NEON) || defined(_M_ARM)
#define GST_CPUID_CHECK_ARM 1
#endif

/**
 * GstCpuid:
 * @mmx: supports the MMX instruction set
 * @mmxext: supports Extended MMX
 * @_3dnow: supports AMD's 3DNow
 * @sse2: supports SSE2
 * @sse3: supports SSE3
 * @ssse3: supports SSSE3
 * @sse4_1: supports SSE4.1
 * @sse4_2: supports SSE4.2
 * @avx: supports AVX
 * @avx2: supports AVX2
 * @neon: supports NEON (32-bit)
 * @neon64: supports NEON (64-bit)
 * @padding: padding field. Ignore, will be zeroed by @GstCpuid.get_supported_sets.
 *
 * The #GstCpuid structure lists all the instruction sets known to GStreamer
 * and the Orc library. Use @GstCpuid.get_supported_sets to fill the structure
 * with the CPU's supported instruction sets.
 *
 * Since: 1.28
 */
typedef struct
{
    bool mmx;
    bool mmxext;
    bool _3dnow;

    bool sse2;
    bool sse3;
    bool ssse3;
    bool sse4_1;
    bool sse4_2;

    bool avx;
    bool avx2;

    bool neon;
    bool neon64;

    guint8 padding[GST_PADDING_LARGE] G_GNUC_UNUSED;
} GstCpuid;

/**
 * gst_cpuid_get_supported_sets:
 *
 * Determines which instruction sets are available.
 *
 * Since: 1.28
 *
 * Returns: (transfer none) : a #GstCpuid
 */
GST_API
const GstCpuid *gst_cpuid_get_supported_sets(void);
G_END_DECLS

#endif
