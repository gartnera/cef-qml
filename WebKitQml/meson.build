# WebKitQml: WebKitWebView, a web view backed by WPE WebKit through its
# WPEPlatform API (-Dwebkit=enabled; needs wpe-webkit-2.0 >= 2.50).
wpe_webkit_dep = dependency('wpe-webkit-2.0', version: '>= 2.50')
wpe_platform_dep = dependency('wpe-platform-2.0', version: '>= 2.50')

webkit_moc = qt6.compile_moc(
  headers: ['../src/webkit/wpewebview.h', '../src/webkit/webkitplugin.h'],
  include_directories: include_directories('../src/core'),
  dependencies: qt_dep,
)

webkit_plugin = shared_module('webkitqmlplugin',
  '../src/webkit/wpewebview.cpp',
  '../src/webkit/wpeplatform.cpp',
  '../src/webkit/webkitplugin.cpp',
  webkit_moc,
  dependencies: [qt_dep, core_dep, wpe_webkit_dep, wpe_platform_dep],
  # GLib headers use `signals` as an identifier.
  cpp_args: ['-DQT_NO_KEYWORDS'],
  build_rpath: core_build_dir,
  install_rpath: plugin_install_rpath,
  install: true,
  install_dir: qml_dir / 'WebKitQml',
)

webkit_qmldir = fs.copyfile('qmldir', install: true, install_dir: qml_dir / 'WebKitQml')
