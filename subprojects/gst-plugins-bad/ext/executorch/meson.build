executorch_source_dir = get_option('executorch_source_dir')
executorch_inc = include_directories(executorch_source_dir)

executorch_sources = [
  'gstexecutorch.c',
  'gstexecutorchinference.cpp',
  'modelinfo.c'
]

executorch_headers = [
  'gstexecutorchinference.h',
]

doc_sources = []
foreach s: executorch_sources + executorch_headers
  doc_sources += meson.current_source_dir() / s
endforeach

plugin_sources += {
  'executorch': pathsep.join(doc_sources)
}

if get_option('executorch').disabled()
  subdir_done()
endif

executorch_dep = dependency('ExecuTorch',
  required : get_option('executorch'),
  method : 'cmake',
  static : false,
)

executorch_operator_deps = [
    cc.find_library('portable_ops_lib'),
    cc.find_library('portable_kernels'),
    cc.find_library('extension_data_loader'),
]

if executorch_dep.found()
  gstexecutorch = library('gstexecutorch',
    executorch_sources,
    c_args : gst_plugins_bad_args,
    cpp_args : ['-std=c++17'],
    link_args : noseh_link_args + [
      '-Wl,--no-as-needed',
      '-L/usr/local/lib',
    ],
    include_directories : [
      configinc,
      libsinc,
      executorch_inc,
    ],
    dependencies : [
      gstbase_dep,
      gstvideo_dep,
      gstanalytics_dep,
      libm,
      executorch_dep,
    ] + executorch_operator_deps,
    install : true,
    install_dir : plugins_install_dir
  )
  plugins += [gstexecutorch]
endif
