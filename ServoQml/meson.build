# ServoQml: ServoWebView, a web view backed by Servo (-Dservo=enabled).
# libservo_qml.so (servo/, Rust) is built with cargo, or taken prebuilt
# from -Dservo_lib=<path>.
servo_lib_opt = get_option('servo_lib')
if servo_lib_opt != ''
  servo_lib = custom_target('servo-lib',
    input: servo_lib_opt,
    output: 'libservo_qml.so',
    command: ['cp', '-f', '@INPUT@', '@OUTPUT@'],
    install: true,
    install_dir: runtime_dir,
  )
else
  find_program('cargo')
  servo_lib = custom_target('servo-lib',
    output: 'libservo_qml.so',
    command: [
      find_program('../scripts/cargo-build.sh'),
      meson.project_source_root() / 'servo' / 'Cargo.toml',
      meson.project_build_root() / 'servo-target',
      '@OUTPUT@',
    ],
    # cargo decides what to rebuild; a no-op run takes a second.
    build_always_stale: true,
    console: true,
    install: true,
    install_dir: runtime_dir,
  )
endif

# servo-qml-host: runs libservo_qml.so in its own process for the plugin
# (the default; SERVO_QML_IN_PROCESS=1 loads the library into the
# application instead). Installed next to libservo_qml.so.
ipc_moc = qt6.compile_moc(
  extra_args: moc_args,
  headers: ['../src/servo/ipc/channel.h'],
  dependencies: qt_dep,
)
qt_core_dep = dependency('qt6', modules: ['Core'])
servo_host = executable('servo-qml-host',
  '../src/servo/host/main.cpp',
  '../src/servo/ipc/channel.cpp',
  ipc_moc,
  include_directories: include_directories('../servo/include'),
  dependencies: qt_core_dep,
  link_with: servo_lib,
  cpp_args: ['-DQT_NO_KEYWORDS'],
  build_rpath: '$ORIGIN',
  install_rpath: '$ORIGIN',
  install: true,
  install_dir: runtime_dir,
)

# Where the installed plugin finds servo-qml-host: its RUNPATH.
servo_conf = configuration_data()
servo_conf.set_quoted('SERVO_QML_HOST_RPATH', plugin_install_rpath)
configure_file(output: 'servoqmlconfig.h', configuration: servo_conf)

servo_moc = qt6.compile_moc(
  extra_args: moc_args,
  headers: ['../src/servo/servowebview.h', '../src/servo/servoplugin.h'],
  include_directories: include_directories('../servo/include', '../src/core'),
  dependencies: qt_dep,
)

servo_plugin = shared_module('servoqmlplugin',
  '../src/servo/servowebview.cpp',
  '../src/servo/servoplugin.cpp',
  '../src/servo/servoapi.cpp',
  '../src/servo/servoipcclient.cpp',
  '../src/servo/ipc/channel.cpp',
  servo_moc,
  ipc_moc,
  include_directories: include_directories('../servo/include', '../src/servo'),
  dependencies: [qt_dep, core_dep],
  # libservo_qml.so is dlopen()ed, in process mode only.
  link_args: ['-ldl'],
  cpp_args: ['-DQT_NO_KEYWORDS'],
  build_rpath: '$ORIGIN:' + core_build_dir,
  install_rpath: plugin_install_rpath,
  install: true,
  install_dir: qml_dir / 'ServoQml',
)

servo_qmldir = fs.copyfile('qmldir', install: true, install_dir: qml_dir / 'ServoQml')
