cmake = import('cmake')
opt_var = cmake.subproject_options()
opt_var.add_cmake_defines({'CMAKE_POSITION_INDEPENDENT_CODE': true, 'mpeghdec_BUILD_UIMANAGER': false})

mpeghdec_proj = cmake.subproject('mpeghdec', options: opt_var)
mpeghdec_dep = mpeghdec_proj.dependency('mpeghdec')

mpeghdec_sources = [
  'gstmpeghdec.c'
]

mpeghdec_headers = [
  'gstmpeghdec.h'
]

doc_sources = []
foreach s: mpeghdec_sources + mpeghdec_headers
  doc_sources += meson.current_source_dir() / s
endforeach

plugin_sources += {
  'mpeghdec': pathsep.join(doc_sources)
}

if mpeghdec_dep.found()
  mpeghdec_defines = []


  gstmpeghdec = library('gstmpeghdec',
    mpeghdec_sources,
    c_args : gst_plugins_bad_args + mpeghdec_defines,
    include_directories : [configinc],
    dependencies : [gstaudio_dep, gstpbutils_dep, mpeghdec_dep],
    install : true,
    install_dir : plugins_install_dir,
  )
  plugins += [gstmpeghdec]
endif
