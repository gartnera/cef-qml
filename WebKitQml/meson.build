# WebKitQml: WebKitWebView, a web view backed by WPE WebKit through its
# WPEPlatform API (-Dwebkit=enabled; needs wpe-webkit-2.0 >= 2.50).
# -Dwebkit_bundle=<prefix>: a WPE WebKit built by scripts/build-wpewebkit.sh,
# found through its pkg-config files and installed next to libcef.so
# (<runtime_dir>/wpe), where the plugin points WebKit at its processes.
webkit_bundle = get_option('webkit_bundle')
wpe_webkit_dep = dependency('wpe-webkit-2.0', version: '>= 2.50')
webkit_cpp_args = []
webkit_install_rpath = plugin_install_rpath
if webkit_bundle != ''
  # The bundle is found through its .pc files: configure with
  # -Dpkg_config_path=<bundle>/lib/pkgconfig.
  found = wpe_webkit_dep.get_variable(pkgconfig: 'prefix')
  if not fs.is_samepath(found, webkit_bundle)
    error('webkit_bundle: wpe-webkit-2.0 comes from ' + found + ', not ' + webkit_bundle +
      ' (add -Dpkg_config_path=' + webkit_bundle / 'lib' / 'pkgconfig' + ')')
  endif
  if not fs.is_dir(webkit_bundle / 'libexec' / 'wpe-webkit-2.0')
    error('webkit_bundle: no libexec/wpe-webkit-2.0 in ' + webkit_bundle)
  endif
  webkit_bundle_dir = runtime_dir / 'wpe'
  install_subdir(webkit_bundle / 'lib', install_dir: webkit_bundle_dir,
    exclude_directories: ['pkgconfig'])
  install_subdir(webkit_bundle / 'libexec', install_dir: webkit_bundle_dir)
  # Plugin -> bundle, relative (the release tree is relocatable).
  webkit_bundle_rel = fs.relative_to(prefix / webkit_bundle_dir, prefix / qml_dir / 'WebKitQml')
  webkit_install_rpath += ':$ORIGIN' / webkit_bundle_rel / 'lib'
  webkit_cpp_args += '-DWEBKIT_QML_BUNDLE="' + webkit_bundle_rel + '"'
endif
wpe_platform_dep = dependency('wpe-platform-2.0', version: '>= 2.50')

webkit_moc = qt6.compile_moc(
  extra_args: moc_args,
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
  link_args: ['-ldl'],
  # GLib headers use `signals` as an identifier.
  cpp_args: ['-DQT_NO_KEYWORDS'] + webkit_cpp_args,
  build_rpath: core_build_dir,
  install_rpath: webkit_install_rpath,
  install: true,
  install_dir: qml_dir / 'WebKitQml',
)

webkit_qmldir = fs.copyfile('qmldir', install: true, install_dir: qml_dir / 'WebKitQml')
