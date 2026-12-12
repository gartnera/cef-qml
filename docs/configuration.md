# Configuration

## Environment variables

| Variable | Effect |
|---|---|
| `CEF_QML_CACHE_DIR` | Profile directory (cookies, cache, local storage). Default: `<GenericDataLocation>/cef-qml/<application name>` (`~/.local/share/cef-qml/<app>`). If another live process holds it, a temporary profile is used instead. App data (`JsonStore`, userscripts) goes to its `cefqml/` subdirectory. |
| `CEF_QML_REMOTE_DEBUGGING_PORT` | Enable the CDP endpoint on this port (see above). |
| `CEF_QML_FLAGS` | Extra Chromium switches, e.g. `"--enable-features=Foo --force-device-scale-factor=2"`. |
| `CEF_QML_OZONE_PLATFORM` | Chromium's Ozone platform. Default: `x11` under the Qt `xcb` platform, `headless` otherwise (including Wayland). |
| `CEF_QML_ENABLE_GPU_COMPOSITING` | Set to keep GPU compositing (disabled by default: frames are read back on the CPU anyway). |
| `CEF_QML_ACCELERATED_PAINT` | `1`: take CEF's frames as GPU buffers (dmabuf), no CPU copy; experimental, see [Frame path](engines.md#frame-path). |
| `CEFQML_FRAME_UPLOAD` | `image`: upload whole CPU frames into a new texture each frame (the pre-FrameNode path), for comparison. |
| `CEF_QML_RUNTIME_DIR` | Directory holding `libcef.so`'s resources, `locales/` and `cef-qml-helper`. Default: the directory of the loaded `libcef.so`. |
| `CEF_QML_LOG_FILE` | Write CEF's log there. |
| `CEF_QML_VERBOSE` | Log at INFO level instead of ERROR. |
| `CEF_QML_ALLOW_MALLOC_REPLACEMENT` | Start even though the process replaced `malloc` (see below; expect crashes). |
| `SERVO_QML_PROFILE_DIR` | `ServoWebView` profile directory (cookies, local storage, cache). Default: none, storage is temporary. |
| `SERVO_QML_CERTIFICATE_PATH` | PEM file of CA certificates for Servo to trust. |
| `SERVO_QML_IN_PROCESS` | `1`: run Servo in the application's process instead of `servo-qml-host`. |
| `SERVO_QML_HOST` | Path of `servo-qml-host` (default: next to the plugin, or in the runtime directory). |
| `SERVO_QML_ALLOW_TEST_CRASH` | `1`: let `ServoWebView.crashEngineForTesting()` abort the Servo process (tests). |
| `WEBKIT_QML_PROFILE_DIR` | `WebKitWebView` profile directory (`data/` and `cache/` inside). Default: WebKit's default session (`$XDG_DATA_HOME/<program name>`). |
| `RUST_LOG` | Servo's log filter, e.g. `warn` (default: errors only). Servo also uses `http_proxy`, `https_proxy` and `no_proxy`. |

Qt logging: the plugin logs under the category `cefqml`
(`QT_LOGGING_RULES="cefqml.info=true"`).
