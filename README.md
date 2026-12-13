# cef-qml

QML bindings for the [Chromium Embedded Framework](https://github.com/chromiumembedded/cef)
(CEF), rendered off-screen into Qt Quick.

cef-qml gives you the primitives to build **your own web browser in QML**, the
way [Quickshell](https://quickshell.outfoxxed.me/) gives you the primitives to
build your own desktop shell: a Chromium web view item, decision requests
(dialogs, permissions, file pickers, downloads), DevTools-protocol scripting,
Chromium's DevTools inspector inside the scene and live QML reloading, plus a library of ready-made browser building blocks
(tabs, address bar, find bar, ...). A complete reference browser built from
those blocks is included. [Servo and WPE WebKit](#engines) are optional
engines behind the same `WebView` type, so tabs of different engines can
share one browser frame.

```qml
import QtQuick
import QtQuick.Window
import CefQml

Window {
    width: 1024; height: 768; visible: true
    CefWebView { anchors.fill: parent; url: "https://example.com"; focus: true }
}
```

| | |
|---|---|
| ![New tab page](docs/screenshots/1-new-tab.png) | ![A web site](docs/screenshots/3-site.png) |
| ![Find in page](docs/screenshots/5-find.png) | ![JavaScript dialog](docs/screenshots/6-dialog.png) |

*The reference browser (`examples/browser/`): new-tab page, a site, find in
page, and a `confirm()` dialog drawn by `RequestOverlay`.*

Documentation: [`CefQml` API](docs/api.md) ·
[`CefQml.Components`](docs/components.md) (browser building blocks, sessions,
userscripts, actions, hot reload) · [Engines](docs/engines.md) (Servo, WebKit,
frame path) · [DevTools and remote control](docs/debugging.md) ·
[Configuration](docs/configuration.md) (environment variables) ·
[Flatpak and launcher](docs/flatpak.md) ·
[Development](docs/DEVELOPMENT.md) (layout, building, tests)

## Install

Linux x86_64 only. The browser engines (CEF 154 / Chromium 154, minimal
distribution; optionally Servo and WPE WebKit) ship with cef-qml.

### Flatpak

Releases ship a Flatpak with all three engines on Qt 6.11 (the KDE 6.11
runtime from Flathub). Download `cef-qml-<version>-x86_64.flatpak` from the
[releases page](https://github.com/gartnera/cef-qml/releases), then:

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user cef-qml-v0.1.0-x86_64.flatpak
flatpak run io.github.gartnera.CefQml              # the reference browser
```

Your browser frame is plain QML outside the Flatpak, so changing it needs no
rebuild:

```sh
flatpak run io.github.gartnera.CefQml --init       # copy the reference browser to
                                                   # ~/.var/app/io.github.gartnera.CefQml/config/cef-qml/
flatpak run io.github.gartnera.CefQml              # now runs that copy (main.qml)
flatpak run io.github.gartnera.CefQml --dev        # dev.qml: reloads on save
```

Edit `BrowserApp.qml` there, or replace it with anything that imports
`CefQml`, `CefQml.Components`, `ServoQml` or `WebKitQml` and the Qt modules of
the KDE runtime. Details: [docs/flatpak.md](docs/flatpak.md).

### Tarball

For a Qt 6 application of your own (tested with Qt 6.4.2, Ubuntu 24.04),
the manual *Release* workflow (Actions → Release → Run workflow) builds a
relocatable tarball, `cef-qml-<version>-linux-x86_64.tar.gz` (CEF and WPE
WebKit), as a workflow artifact; releases do not include it for now. Extract
it anywhere:

```sh
tar xf cef-qml-0.1.0-linux-x86_64.tar.gz      # creates ./cef-qml/
export QML_IMPORT_PATH=$PWD/cef-qml/qml
/usr/lib/qt6/bin/qml cef-qml/share/cef-qml/examples/browser/main.qml
# or: cef-qml/bin/cef-qml (the launcher; see docs/flatpak.md)
```

The tree is relocatable; the plugin finds Chromium relative to itself, so
`QML_IMPORT_PATH` is the only thing to set:

```
cef-qml/
  bin/cef-qml                 launcher (runs a QML frame)
  qml/CefQml/                 QML plugin, qmldir, Components/ (CefQml.Components)
  qml/WebKitQml/              WebKitWebView plugin (the WebKit engine)
  lib/cef-qml/                libcef.so, Chromium resources, locales/, cef-qml-helper
  lib/cef-qml/wpe/            WPE WebKit, built for the tarball (lib/, libexec/)
  share/cef-qml/examples/     reference browser
  README.md  docs/  BUILDINFO  LICENSES/
```

The tarball is built against Qt 6.4 on Ubuntu 24.04. The plugin only uses
public Qt API, so later Qt 6 releases should load it as well (Qt keeps binary
compatibility within Qt 6), but only Qt 6.4 is tested. Chromium needs the usual
desktop libraries (`libnss3`, `libasound2`, `libgbm1`, `libxkbcommon0`, ...);
any system that runs Chrome has them. The bundled WPE WebKit links these
Ubuntu 24.04 packages, loaded only on `import WebKitQml`: `libsoup-3.0-0`,
`libicu74`, `libharfbuzz0b`, `libharfbuzz-icu0`, `libfontconfig1`,
`libfreetype6`, `libxml2`, `libxslt1.1`, `libsqlite3-0`, `libwebp7`,
`libwebpdemux2`, `libwebpmux3`, `libjpeg-turbo8`, `libpng16-16t64`,
`liblcms2-2`, `libgcrypt20`, `libtasn1-6`, `libepoxy0`, `libgbm1`,
`libdrm2`, `libxkbcommon0`, `libatomic1` (plus GLib). Use glibc malloc (see
[Limitations](#limitations)).

### Build from source

```sh
# Ubuntu 24.04
sudo apt install meson ninja-build g++ pkg-config qt6-base-dev qt6-declarative-dev \
  qml6-module-qtquick qml6-module-qtquick-window qml6-module-qtqml-workerscript \
  qml6-module-qttest qml-qt6 qt6-declarative-dev-tools
meson setup build            # downloads the CEF minimal distribution (~310 MB)
meson compile -C build
QML_IMPORT_PATH=build /usr/lib/qt6/bin/qml examples/browser/main.qml
```

Requires Meson >= 1.3. The complete package list CI uses, including the Wayland
test suite's `weston` and `qt6-wayland`, is
[`.github/apt-packages.txt`](.github/apt-packages.txt).

The build tree is directly usable (`QML_IMPORT_PATH=<builddir>`), and
`meson install` installs the module into `<libdir>/qt6/qml` and the runtime
into `<libdir>/cef-qml`. Options (`meson configure`): `qml_dir`,
`runtime_dir`, `examples`. When both directories are inside the prefix the
plugin's RPATH is relative (`$ORIGIN/...`), so the whole prefix can be moved;
`scripts/make-release.sh` builds the release tarball that way. Contributor
notes: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

Optional: `qml6-module-qtquick-dialogs` lets the reference browser answer
`<input type=file>` with Qt's file dialog (otherwise file pickers are
canceled).

## Quickstart

### A web view

```qml
import QtQuick
import QtQuick.Window
import CefQml

Window {
    width: 1024; height: 768; visible: true
    title: web.title

    CefWebView {
        id: web
        anchors.fill: parent
        focus: true
        url: "https://example.com"
        onLoadFinished: (url, status) => console.log("loaded", url, status)
        onNewWindowRequested: (url, userGesture, background) => web.url = url
    }
}
```

`CefWebView` handles mouse, wheel, keyboard and IME input, the clipboard
(through Qt's clipboard), `<select>` popups, tooltips and cursors. Hidden
views (`visible: false` or `active: false`) stop rendering.

### Scripting

```qml
CefWebView {
    id: web
    url: "https://example.com"

    // Run in every document before the page's own scripts.
    userScripts: ["document.addEventListener('DOMContentLoaded', () => console.log('hi'))"]
    onConsoleMessage: (level, message, source, line) => console.log("page:", message)

    onLoadFinished: {
        // Evaluate JavaScript; promises are awaited, the result comes back as JSON.
        web.evaluateJavaScript("document.querySelectorAll('a').length",
                               (result, error) => console.log("links:", result, error))
        // Any Chrome DevTools Protocol method...
        web.devToolsMethod("Page.captureScreenshot", { format: "png" },
                           (result, error) => shot.source = "data:image/png;base64," + result.data)
    }

    // ...and its events (enable the domain first).
    Component.onCompleted: web.devToolsMethod("Network.enable")
    onDevToolsEvent: (method, params) => {
        if (method === "Network.requestWillBeSent") console.log(params.request.url)
    }
}
Image { id: shot }
```

### Answering requests

Connect a handler to take over a decision; leave it unconnected for the
default (JavaScript dialogs dismissed, permissions denied, file dialogs
canceled, downloads saved to the user's download directory).

```qml
CefWebView {
    onJavaScriptDialogRequested: dialog => {
        if (dialog.type === CefJavaScriptDialog.Confirm) dialog.accept()
        else dialog.reject()
    }
    onPermissionRequested: request => request.origin.toString().startsWith("https://meet.example")
                                      ? request.grant() : request.deny()
    onFileDialogRequested: request => request.accept(["/home/me/report.pdf"])
    onDownloadRequested: download => download.accept("/tmp/downloads/")
}
```

### A whole browser

```qml
import QtQuick
import QtQuick.Window
import CefQml.Components

Window {
    width: 1280; height: 820; visible: true
    title: browser.title
    color: Style.background
    Component.onCompleted: Style.accent = "#e0a"   // theme every component

    Browser {
        id: browser
        anchors.fill: parent
        focus: true
        initialUrls: ["https://example.com", "https://github.com"]
    }
}
```

Or compose your own from the pieces:

```qml
import QtQuick
import QtQuick.Window
import CefQml
import CefQml.Components

Window {
    width: 1280; height: 820; visible: true
    Column {
        anchors.fill: parent
        TabStrip { id: strip; width: parent.width; tabs: tabs; onNewTabRequested: tabs.openTab("https://duckduckgo.com") }
        NavigationBar { id: nav; width: parent.width; view: tabs.currentView }
        WebTabs {
            id: tabs
            width: parent.width; height: parent.height - strip.height - nav.height
            Component.onCompleted: openTab("https://example.com")
            RequestOverlay { anchors.fill: parent; tabs: tabs }
        }
    }
}
```

## Engines

Every view type derives from [`WebView`](docs/api.md#webview-the-engine-neutral-base-type),
and the components are typed against it, so one browser frame can hold tabs
of different engines ([details](docs/engines.md)):

| Engine | QML type | Module | Status |
|---|---|---|---|
| Chromium (CEF) | `CefWebView` | `CefQml` (always built) | Complete: DevTools, CDP, userscripts, requests. |
| [Servo](https://servo.org) | `ServoWebView` | `ServoQml` (`-Dservo=enabled`) | Experimental; runs in its own process. |
| [WPE WebKit](https://wpewebkit.org) | `WebKitWebView` | `WebKitQml` (`-Dwebkit=enabled`, WPE WebKit >= 2.50) | Experimental. |

`Browser` opens a tab in another engine with `openTab(url, { engine: "servo" })`
or the `engine.*` actions; `engineFor` picks one per site.

## Limitations

- **glibc malloc only.** `libcef.so` carries Chromium's allocator shim, which
  frees memory that glibc handed out. Processes that replace `malloc`
  (jemalloc, tcmalloc, mimalloc, ...) crash, so the plugin refuses to start
  CEF there. This is why **Quickshell is not supported** (it links jemalloc).
- **Off-screen rendering only.** Pages are rendered by Chromium into memory
  and drawn as a Qt Quick texture (a CPU copy of the changed area per frame,
  unless `CEF_QML_ACCELERATED_PAINT` is on; see [Frame path](docs/engines.md#frame-path));
  there are no native child windows. Chromium's own popups and menus (context menu, permission
  bubbles, file pickers, ...) do not exist: the host decides through the
  request signals.
- **Headless Ozone by default.** Off-screen browsers never create native
  surfaces, so Chromium runs with the `headless` Ozone platform (or `x11` on
  X11); its clipboard is bridged through Qt's clipboard.
- **Sessions** restore each tab's current page, title, favicon, zoom and
  mute state, not its back/forward history or form contents.
- **One CEF per process**, initialized on first use, shut down when the Qt
  application exits. One browser process per profile directory.
- Linux x86_64 only. Tested with Qt 6.4.2 (Ubuntu 24.04), offscreen and
  Wayland (Weston) platforms. No sandbox (`no_sandbox`).
- **Userscripts** cover a Greasemonkey/Tampermonkey subset (see
  [Userscripts](docs/components.md#userscripts)): no scripts in out-of-process (cross-site)
  iframes, `about:blank` or `srcdoc` frames; changes reach new documents
  only; `GM_xmlhttpRequest` uses Qt's network stack without Chromium's
  cookies; no `@resource`, menu commands, notifications, value-change
  listeners or automatic updates.
- **DevTools** inspect the page target of one view; there is no
  remote-target discovery (`chrome://inspect`), and `DevToolsPanel` and the
  `devtools.*` actions treat a DevTools view as the page it inspects (no
  DevTools for DevTools).
- **Link hints, `focusInput` and `scrollPage`** reach the main frame and its
  same-origin iframes, not cross-origin ones (out-of-process iframes) or
  closed shadow roots.

## Testing

`meson test -C build --print-errorlogs` runs the suites (offscreen,
Wayland, remote control; `servo-*` and `webkit-*` with those engines
enabled). How the suites, CI and the release tarball work:
[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md#build-and-test).

## License

The cef-qml sources do not carry a license file yet. CEF is distributed under
a BSD license (`LICENSE.txt` of the CEF distribution); Chromium and its
third-party components come with their own licenses, listed in the CEF
distribution's `CREDITS.html`. WPE WebKit is LGPL-2.1 and BSD licensed,
with third-party code under its own licenses. Release tarballs include all
of these under `LICENSES/` (`LICENSES/wpewebkit/` for WebKit).
