moc_files = qt6.compile_moc(
  extra_args: moc_args,
  headers: [
    '../src/cefwebview.h',
    '../src/cefcontext.h',
    '../src/plugin.h',
    '../src/requests.h',
    '../src/hotreload.h',
    '../src/jsonstore.h',
    '../src/historystore.h',
    '../src/bookmarkstore.h',
    '../src/sitesettings.h',
  ],
  include_directories: include_directories('../src/core'),
  dependencies: qt_dep,
)

# EGL headers enable CEF_QML_ACCELERATED_PAINT (src/dmabufimporter.cpp).
egl_dep = dependency('egl', required: false)
plugin_args = ['-DQT_NO_KEYWORDS']
if egl_dep.found()
  plugin_args += '-DCEFQML_HAVE_EGL'
endif

plugin = shared_module('cefqmlplugin',
  '../src/plugin.cpp',
  '../src/cefcontext.cpp',
  '../src/cefwebview.cpp',
  '../src/cefclient.cpp',
  '../src/keymap.cpp',
  '../src/requests.cpp',
  '../src/hotreload.cpp',
  '../src/jsonstore.cpp',
  '../src/historystore.cpp',
  '../src/bookmarkstore.cpp',
  '../src/contentsettings.cpp',
  '../src/sitesettings.cpp',
  '../src/dmabufimporter.cpp',
  moc_files,
  dependencies: [qt_dep, cef_dep, core_dep, egl_dep],
  cpp_args: plugin_args,
  link_args: ['-ldl'],
  build_rpath: runtime_build_dir + ':' + core_build_dir,
  install_rpath: plugin_install_rpath,
  install: true,
  install_dir: qml_dir / 'CefQml',
)

qmldir_file = fs.copyfile('qmldir', install: true, install_dir: qml_dir / 'CefQml')

# Pure-QML module CefQml.Components, linked into the build tree so
# QML_IMPORT_PATH=<builddir> picks up edits without rebuilding.
foreach m : ['Components']
  install_subdir(m, install_dir: qml_dir / 'CefQml')
  run_command('ln', '-sfn', meson.current_source_dir() / m, meson.current_build_dir() / m,
    check: true)
endforeach
