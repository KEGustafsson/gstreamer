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

#include "gstcpuid.h"

#include <glib/glib.h>

#if defined(__linux__) && defined(__ARM_ARCH)
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif

#if defined(_MSC_VER)
// Contains the definition of __cpuidex
#include <intrin.h>
#endif

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#include <string.h>
#include <stdbool.h>

#ifdef GST_CPUID_CHECK_X86
#ifndef _MSC_VER
#include <cpuid.h>
#include <immintrin.h>
#endif

static inline guint32
get_xcr0_low ()
{
  guint32 xcr0;

#if (defined(_MSC_VER) && _MSC_VER >= 1400) || (defined(__GNUC__) && __GNUC__ >= 9) || (defined(__clang__) && __clang_major__ >= 9)
  xcr0 = (guint32) _xgetbv (0);
#elif defined(__GNUC__)

__asm__ ("xorl %%ecx, %%ecx\n" "xgetbv\n":"=a" (xcr0)
:
#if defined(__i386__)
:    "ecx", "edx"
#else
:    "rcx", "rdx"
#endif
      );

#else /* _MSC_VER < 1400 */
#error "_MSC_VER < 1400 is not supported"
#endif /* _MSC_VER && _MSC_VER >= 1400 */
  return xcr0;
}

static inline void
get_cpuid (int reg[4], int level, int count)
{
#if defined(_MSC_VER)
  __cpuidex (reg, level, count);

#elif defined(__INTEL_COMPILER)
  __cpuid (reg, level);

#elif defined(__GNUC__) || defined(__clang__)
  __cpuid_count (level, count, reg[0], reg[1], reg[2], reg[3]);

#if defined(__i386__) && defined(__PIC__)
  // %ebx may be the PIC register
__asm__ ("xchg{l}\t{%%}ebx, %1\n\t" "cpuid\n\t" "xchg{l}\t{%%}ebx, %1\n\t":"=a" (reg[0]), "=r" (reg[1]), "=c" (reg[2]),
      "=d" (reg
          [3])
:    "0" (level), "2" (count));

#else
__asm__ ("cpuid\n\t":"=a" (reg[0]), "=b" (reg[1]), "=c" (reg[2]),
      "=d" (reg[3])
:    "0" (level), "2" (count));
#endif
#endif
}
#endif // __x86_64__

static inline void
get_supported_sets (GstCpuid * arch)
{
  g_assert (arch != NULL);

  memset (arch, 0, sizeof (GstCpuid));
#if defined(_WIN32) && defined(_M_ARM64)
  // On Windows, for desktop applications, we are on always on ARMv8 (aarch64)
  // See https://gitlab.freedesktop.org/gstreamer/orc/-/commit/d89d0f7f26c1a39c5067e7ee9f46b72e51aec1d5
  arch->neon = 1;
  arch->neon64 = 1;
#elif defined (__APPLE__) && defined (__arm64__) && TARGET_OS_OSX
  // Consider all Arm64 Apple devices as including NEON -Amy
  // See https://gitlab.freedesktop.org/gstreamer/orc/-/commit/7a60e2074d425b7ad1192ff48ac87af4246a04c4
  arch->neon = 1;
  arch->neon64 = 1;
#elif defined(__ARM_ARCH)
  // If Linux, rely on getauxval; otherwise search Arm macros
  // https://developer.arm.com/documentation/dui0774/b/other-compiler-specific-features/predefined-macros
#if defined(__linux__) && (!defined(__ANDROID_API__) || __ANDROID_API__ >= 18)
  arch->neon = bool (getauxval (AT_HWCAP) & HWCAP_NEON);
#elif defined(__ARM_NEON) || defined(__aarch64__)
  arch->neon = 1;
#endif
#if defined(__aarch64__)
  arch->neon64 = arch->neon;
#endif

#elif defined(GST_CPUID_CHECK_X86)
  int regs1[4];
  get_cpuid (regs1, 0x80000000, 0x0);

  // Supports extended functions?
  if (regs1[0] >= 0x80000001) {
    int regsext[4];
    get_cpuid (regsext, 0x80000001, 0);

    // AMD extensions
    arch->mmxext = regsext[3] >> 22 & 1;
    arch->_3dnow = regsext[3] >> 31 & 1;
  }

  get_cpuid (regs1, 0x1, 0x0);

  // OS can explicitly disable the usage of SSE/AVX extensions
  // by setting an appropriate flag in CR0 register
  //
  // https://docs.kernel.org/admin-guide/hw-vuln/gather_data_sampling.html

  guint8 sse_state_os_enabled = 1;
  guint8 avx_state_os_enabled = 1;

  // OSXSAVE: A value of 1 indicates that the OS has set CR4.OSXSAVE[bit
  // 18] to enable XSETBV/XGETBV instructions to access XCR0 and
  // to support processor extended state management using
  // XSAVE/XRSTOR.
  const bool osxsave = regs1[2] >> 27 & 1;
  if (osxsave) {
    const guint32 xcr0 = get_xcr0_low ();

    sse_state_os_enabled = xcr0 >> 1 & 1;
    avx_state_os_enabled = xcr0 >> 2 & sse_state_os_enabled;
  }

  arch->mmx = regs1[3] >> 23 & 1;
  arch->sse2 = regs1[3] >> 26 & sse_state_os_enabled;
  arch->sse2 = regs1[3] >> 26 & sse_state_os_enabled;
  arch->sse3 = regs1[2] >> 0 & sse_state_os_enabled;
  arch->ssse3 = regs1[2] >> 9 & sse_state_os_enabled;
  arch->sse4_1 = regs1[2] >> 19 & sse_state_os_enabled;
  arch->sse4_2 = regs1[2] >> 20 & sse_state_os_enabled;

  arch->avx = regs1[2] >> 28 & avx_state_os_enabled;

  int regs7[4];
  get_cpuid (regs7, 0x7, 0x0);
  arch->avx2 = regs7[1] >> 5 & avx_state_os_enabled;
#endif
}

const GstCpuid *
gst_cpuid_get_supported_sets ()
{
  static gsize once = 0;
  static GstCpuid cpuid;
  if (g_once_init_enter (&once)) {
    get_supported_sets (&cpuid);
    g_once_init_leave (&once, 1);
  }

  return &cpuid;
}
