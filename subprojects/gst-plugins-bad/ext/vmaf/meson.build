vmaf_sources = [
  'gstvmafconvert.c',
  'gstvmafelement.c',
  'gstvmafplugin.c',
]

vmaf_headers = [
  'gstvmafconvert.h',
  'gstvmafenums.h',
  'gstvmafelement.h',
]

doc_sources = []
foreach s: vmaf_sources + vmaf_headers
  doc_sources += meson.current_source_dir() / s
endforeach

plugin_sources += {
  'vmaf': pathsep.join(doc_sources)
}

if get_option('vmaf').disabled()
  subdir_done()
endif

libvmaf_dep = dependency('libvmaf', required : get_option('vmaf'))
if libvmaf_dep.found()
  gstvmaf = library('gstvmaf',
    vmaf_sources,
    c_args : gst_plugins_bad_args + ['-DGST_USE_UNSTABLE_API', '-DHAVE_LIBVMAF'],
    include_directories : [configinc],
    dependencies : [gstvideo_dep, gstbase_dep, gst_dep, libvmaf_dep],
    install : true,
    install_dir : plugins_install_dir,
  )
  pkgconfig.generate(gstvmaf, install_dir : plugins_pkgconfig_install_dir)
  plugins += [gstvmaf]
endif

