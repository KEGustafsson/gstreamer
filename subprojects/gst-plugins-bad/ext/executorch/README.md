## Executorch Build Instructions

### Build

1. Do a checkout of [executorch v0.5.0]( https://github.com/pytorch/executorch)
2. `$SRC_DIR` and `$BUILD_DIR` are local source and build directories
```bash
 $ cd $SRC_DIR
 $ git clone --branch v0.5.0-rc3 https://github.com/pytorch/executorch.git
 $ cd executorch
 $ git submodule sync
 $ git submodule update --init
```

3. Create a python virtual env & install dependencies
```
 $ python -m venv executorch_venv
 $ source executorch_venv/bin/activate
 $ pip install cmake==3.26
 $ ./install_requirements.sh
```

4. Build the executorch runtime components
```bash
 $ mkdir $BUILD_DIR/executorch && cd $BUILD_DIR/executorch
 $ cmake $SRC_DIR/executorch -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DEXECUTORCH_BUILD_EXTENSION_TENSOR=ON -DEXECUTORCH_BUILD_EXTENSION_DATA_LOADER=ON   -DEXECUTORCH_BUILD_EXTENSION_MODULE=ON -DEXECUTORCH_BUILD_EXTENSION_RUNNER_UTIL=ON -DCMAKE_INSTALL_PREFIX=/usr/local -DEXECUTORCH_BUILD_EXECUTOR_RUNNER=OFF
 $ make -j9
 $ sudo make install
```

5. Build gstreamer with executorch build dir
```bash
 $ cd gstreamer
 $ meson setup builddir -Dgst-plugins-bad:executorch_source_dir=$SRC_DIR
 $ ninja -C builddir
```
