# Engines

Every engine renders off-screen into the Qt Quick scene and implements
[`WebView`](api.md#webview-the-engine-neutral-base-type), so the components in
[`CefQml.Components`](components.md) work with any of them. Chromium
(`CefWebView`, [API](api.md#cefwebview-item)) is the default and complete one;
Servo and WebKit are optional modules.

## Servo (experimental)

`ServoQml` is an optional second engine: `ServoWebView`, a web view backed by
[Servo](https://servo.org) (the `servo` crate, 0.7.0), rendered off-screen into
the scene the same way `CefWebView` is. It is a demo of how a non-Chromium
engine fits next to CEF, not a replacement for it: none of `CefQml.Components`
use it yet.

| | |
|---|---|
| ![Servo](screenshots/7-servo.png) | ![Servo next to Chromium](screenshots/8-servo-compare.png) |

*`examples/servo/`: servo.org in Servo, and Wikipedia in Servo (left) next to
Chromium (right). Servo draws the CSS `mask-image` icons as black squares.*

Servo is Rust and only ships as a crate (its releases contain `servoshell`,
not a library), so `servo/` wraps it in a C API
([`servo/include/servo_qml.h`](../servo/include/servo_qml.h)) built as
`libservo_qml.so`. Enable it with:

```sh
meson setup build -Dservo=enabled       # needs cargo (Rust >= 1.88)
meson compile -C build                  # first build compiles Servo: ~10-15 min
QML_IMPORT_PATH=build /usr/lib/qt6/bin/qml examples/servo/main.qml -- https://servo.org
```

The first build downloads Servo's crates and a prebuilt SpiderMonkey and
compiles the rest (about 2.6 GB in `build/servo-target`); later builds only
relink. `-Dservo_lib=/path/to/libservo_qml.so` uses an already built library
instead of cargo. `libservo_qml.so` and `servo-qml-host` install next to
`libcef.so`, the module into `<qml_dir>/ServoQml`.

```qml
import ServoQml

ServoWebView {
    anchors.fill: parent
    url: "https://servo.org"
    focus: true
    onNewWindowRequested: (url) => this.url = url    // target=_blank, window.open
}
```

`ServoWebView` is a [`WebView`](api.md#webview-the-engine-neutral-base-type), like
`CefWebView`, so QML typed against `WebView` works with either. As Servo
fills it in:

| Member | |
|---|---|
| `engine`, `features` | `"servo"`; `features` is `["discard"]`. |
| `processMode` | `"process"` (Servo runs in `servo-qml-host`, the default) or `"in-process"` (`SERVO_QML_IN_PROCESS=1`). |
| `url`, `title`, `loading`, `loadProgress`, `canGoBack`, `canGoForward`, `hoveredUrl`, `zoomFactor`, `active`, `ready`, `frameCount`, `framePath` | `loadProgress` is 0.1 / 0.5 / 1 (started, `<head>` parsed, complete). |
| `goBack()`, `goForward()`, `reload()`, `loadHtml(html)` | |
| `runJavaScript(script)`, `evaluateJavaScript(script, callback)` | `callback(result, error)`; results are JSON-like values, DOM nodes become strings such as `"[object Element]"`. Promises are not awaited. |
| `sendMouseClick()`, `sendMouseMove()`, `sendMouseWheel()`, `sendKey()` | |
| `loadStarted(url)`, `loadFinished(url, httpStatusCode)` | `httpStatusCode` is 0: Servo does not report it. |
| `consoleMessage(level, message, source, line)` | `level` is a `WebView.ConsoleLevel` (`console.log` is `Info`); no source or line. |
| `newWindowRequested(url, userGesture, background)` | target=_blank and `window.open` (always `true`, `false`); Servo was told no. Unconnected, the URL opens in the view. |
| `renderProcessTerminated(status, reason)`, `crashed(reason)` | Servo reported a crash, or its process died (`status` 0). After the process died the view is empty (`ready` false) until `reload()` or a new `url` starts a new Servo process. |
| `discarded` | Frees the Servo view; `false` or `reload()` loads `url` again. |

The rest of `WebView` is there but does nothing yet: `find()` reports no
matches, `navigationHistory()` is empty, `audioMuted` stays `false`,
`stop()` and the edit commands are no-ops.

How it works: by default Servo runs in its own process, `servo-qml-host`
(started by the first view, next to `libservo_qml.so`), so a Servo crash
or a Servo allocator (it may use jemalloc) never takes the application down.
The plugin talks to it over a Unix socket
([`src/servo/ipc/protocol.h`](../src/servo/ipc/protocol.h)): input, navigation
and JavaScript go there, page state comes back, and frames arrive through
shared memory (two `memfd` buffers per view, no copy over the socket). When
the host dies, every view reports `renderProcessTerminated` and the next view
(or `reload()`) starts a new one. Inside the host, Servo wakes the host's
event loop from its own threads and the main thread spins Servo; each view
renders into its own software (Mesa llvmpipe) GL context and frames are read
back, as with CEF.

`SERVO_QML_IN_PROCESS=1` loads `libservo_qml.so` into the application
instead (Servo then runs on the GUI thread, can only start once, and a Servo
crash is the application's). `SERVO_QML_HOST` names the host binary if it is
not next to the plugin or in the runtime directory.

Not there yet (Servo's embedding API has most of these, the wrapper does
not expose them): JavaScript dialogs, `<select>` popups, context menus,
permission and file-chooser requests, downloads, find in page, favicons,
DevTools, IME composition, touch, a `stop()`. Hardware-accelerated rendering
(dmabufs from the host, like `CEF_QML_ACCELERATED_PAINT`) would remove the
CPU copies. Servo itself has
[web compatibility gaps](https://servo.org/wpt/).

## WebKit (experimental)

`WebKitQml` is an optional third engine: `WebKitWebView`, a
[`WebView`](api.md#webview-the-engine-neutral-base-type) backed by
[WPE WebKit](https://wpewebkit.org) (2.50 or newer) through its WPEPlatform
API. WebKit renders on the CPU into shared-memory buffers; only the damaged
rectangles are copied and uploaded ([Frame path](#frame-path)). Pages run in
WebKit's own web processes, so a page crash reports
`renderProcessTerminated` and `reload()` recovers.

```sh
meson setup build -Dwebkit=enabled      # needs wpe-webkit-2.0 and wpe-platform-2.0
meson compile -C build
meson test -C build webkit-offscreen webkit-wayland
```

Release tarballs include `WebKitQml` together with a WPE WebKit built for
them (`lib/cef-qml/wpe`), so the system needs no WPE WebKit packages; the
plugin points WebKit at the bundled processes. See
[Release builds](DEVELOPMENT.md#ci-and-releases).

```qml
import WebKitQml

WebKitWebView { anchors.fill: parent; url: "https://wpewebkit.org"; focus: true }
```

`WebKitWebView` is a [`WebView`](api.md#webview-the-engine-neutral-base-type);
as WebKit fills it in:

| Member | |
|---|---|
| `engine`, `features` | `"webkit"`; `features`: `find`, `edit`, `history`, `stop`, `audio`, `discard`, `security`, `editableFocus`, `contextMenu`, `fullscreen`. |
| `url`, `title`, `loading`, `loadProgress`, `canGoBack`, `canGoForward`, `hoveredUrl`, `zoomFactor`, `audioMuted`, `fullscreen`, `active`, `ready`, `frameCount`, `framePath`, `discarded`, `editableFocused`, `secure`, `certificate` | `certificate` has `errors`, `mixedContent`, `subject`, `issuer`, `organization`, `validFrom`, `validTo` (no `protocol`). |
| `goBack()`, `goForward()`, `reload()`, `reloadIgnoringCache()`, `stop()`, `loadHtml(html)`, `navigationHistory()`, `goToHistoryEntry(index)` | History entries have `url`, `title`, `current`. |
| `runJavaScript(script)`, `evaluateJavaScript(script, callback)` | Evaluated in the page's global scope; promises are awaited; results are JSON-like. |
| `find()`, `stopFinding()`, `findResult(count, activeMatch, final)` | WebKit does not report the selected match: `activeMatch` follows `find()` calls. |
| `copy()`, `cut()`, `paste()`, `selectAll()`, `undo()`, `redo()` | |
| `sendMouseClick()`, `sendMouseMove()`, `sendMouseWheel()`, `sendKey()` | |
| `loadStarted(url)`, `loadFinished(url, httpStatusCode)`, `loadFailed(code, text, url)` | `loadStarted` once the new document committed, as with CEF. `loadFailed` has WebKit's error codes (WebKit then shows its error page). |
| `consoleMessage(level, message, source, line)` | From a script wrapping the page's `console` (the page can see and replace it); `source` and `line` only for uncaught errors. |
| `newWindowRequested(url, userGesture, background)` | target=_blank and `window.open`; WebKit was told no; `background` for a middle click. Unconnected, the URL opens in the view. |
| `contextMenuRequested(x, y, linkUrl, selectedText, editable)`, `closeRequested()` | WebKit's own context menu is suppressed. |
| `renderProcessTerminated(status, reason)`, `terminateWebProcess()` | `status` is WebKit's termination reason (0 crashed, 1 memory limit, 2 terminated by the application); `url` and `title` stay; `reload()` starts a new web process. |

Not there yet: `navigationRequested`, `tooltip`, `icon` (favicons), the
JavaScript dialogs, permission, file-chooser and download requests (WebKit
answers them itself), DevTools, userscripts, IME composition, touch, and
GPU buffers (dmabufs from WebKit, which would remove the CPU copies).

How it works: [`src/webkit/wpeplatform.cpp`](../src/webkit/wpeplatform.cpp)
implements WPEPlatform's display, toplevel and view. The display offers no
DRM device or EGL display, so WebKit renders with Skia on the CPU into
shared-memory buffers. Each buffer reaches `render_buffer`, which copies
its damaged rectangles into the view's frame. The buffer is reported
rendered when Qt presents the frame, so WebKit paces itself to Qt. Web
content runs in `WPEWebProcess`, networking in `WPENetworkProcess`; WebKit
itself runs on the GLib main loop that Qt's event dispatcher drives on Linux.
`WEBKIT_QML_PROFILE_DIR` sets the profile directory (default: WebKit's
default network session).

## Engine tabs in the browser

With `ServoQml` or `WebKitQml` installed, `WebTabs` (and so `Browser`)
opens Servo or WebKit tabs next to Chromium ones: the same tab strip,
address bar, find bar, history, sessions and actions drive all of them. A tab's engine is chosen when it opens:

```qml
Browser {
    defaultEngine: "chromium"                       // new tabs
    // Per-site choice: (url) => engine name, or "" for defaultEngine.
    engineFor: url => url.toString().startsWith("https://servo.org") ? "servo" : ""
}
// browser.controller.openTab(url, { engine: "servo" })
// browser.navigate(url, { newTab: true, engine: "servo" })
// browser.tabs.setEngine(index, "chromium")        // reopen a tab in another engine
```

- `WebTabs.availableEngines` lists the engines that can open tabs
  (`["chromium", "servo", "webkit"]` when both modules load; Components
  does not import them, so a build without them works unchanged). `viewDelegates`
  adds your own: `{ myengine: Component { MyWebView {} } }` for any
  `WebView` subclass.
- Actions: `engine.chromium`, `engine.servo` and `engine.webkit` ("Reopen tab in ..." in
  the command palette) and `engine.set` (`{ engine, index }`) move a tab
  to another engine, keeping its URL, title, icon and zoom
  (`WebTabs.tabReplaced`). `tab.new` takes `{ engine }`. Tabs in an engine
  other than `defaultEngine` show its name after the address field; click
  it to go back.
- Sessions, recently closed tabs and duplicated tabs keep their engine
  (`engine` in the saved entries). Servo and WebKit tabs can be discarded
  and restore lazily like Chromium ones.
- What a Servo or WebKit tab lacks turns itself off through
  `WebView.supports()`: DevTools (`devtools.*` actions disabled),
  userscripts (not attached), "Clear cookies and site data", pushState
  history entries, decision requests (the engine answers them itself). Link hints, `focusInput` and
  `scrollPage` run their page script through `evaluateJavaScript`.

## Frame path

Every engine renders off-screen; its frames become a texture in the Qt
Quick scene graph. `WebView.framePath` says which way a view's frames take:

| `framePath` | When | Cost per frame |
|---|---|---|
| `gl-texture` | Qt Quick renders with OpenGL (default on Wayland, X11, eglfs) | CPU copy of the changed rows out of the engine's buffer, upload of those rows into one persistent texture (`glTexSubImage2D`). |
| `image` | Any other scene graph backend (software, Vulkan, ...), or `CEFQML_FRAME_UPLOAD=image` | Whole-frame copy, a new texture from the whole image. |
| `external` | `CefWebView` with `CEF_QML_ACCELERATED_PAINT=1` | No CPU copy: Chromium composites on the GPU and hands over a dmabuf, which is copied GPU-to-GPU into a texture shared with the scene graph. |

Chromium and WebKit report which rectangles changed (`OnPaint`'s dirty
rects, `render_buffer`'s damage); Servo hands over whole frames, which are
compared row by row so only the changed bands are uploaded.

`CEF_QML_ACCELERATED_PAINT=1` is **experimental**: it needs a GPU usable by
Chromium's GPU process, Qt Quick on OpenGL over EGL (Wayland, eglfs, or
`QT_XCB_GL_INTEGRATION=xcb_egl` on X11) and `EGL_EXT_image_dma_buf_import`.
When those are missing the plugin logs why (category `cefqml.dmabuf`) and
keeps CPU frames; when Chromium cannot start its GPU process it falls back
to software compositing and CPU frames by itself. It has not been validated
on GPU hardware by CI (the CI machines have none).

`scripts/bench-frames.qml` measures a path:

```sh
time qml6 scripts/bench-frames.qml -- --engine=chromium --scene=full --seconds=10
time qml6 scripts/bench-frames.qml -- --engine=webkit --scene=small     # -Dwebkit=enabled
time env CEF_QML_ACCELERATED_PAINT=1 qml6 scripts/bench-frames.qml -- --scene=full
```

It prints the engine's and the window's frames per second and `framePath`;
`time` gives the CPU used by the whole process tree.
