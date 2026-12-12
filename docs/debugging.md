# DevTools and remote control

## DevTools

Chromium's DevTools inspector runs inside the scene as an ordinary
off-screen `CefWebView`: set its `devToolsFor` to the view to inspect.

```qml
CefWebView { id: page; anchors.fill: parent; url: "https://example.com" }
CefWebView {
    id: inspector
    devToolsFor: page                     // Chromium's DevTools for `page`
    onCloseRequested: destroy()           // closeDevTools(), page closed, ...
}
// page.inspectElementAt(x, y)            // reveal an element in Elements
// page.closeDevTools()                   // the page keeps running
```

`DevToolsPanel` (in `CefQml.Components`) does the layout: the page area
goes inside it, and it docks a frontend at the bottom or right with a
draggable splitter, opens it as a tab after the inspected one (`tabs`), or
in a `Window` of its own (`dock`: `"bottom"`, `"right"`, `"tab"`,
`"window"`; changing it moves open DevTools). Each view gets its own
frontend; the docked one follows `view`, so switching tabs switches
DevTools too.

| `DevToolsPanel` | |
|---|---|
| `view`, `tabs`, `dock` | The view whose docked DevTools are shown (usually the current tab), the `WebTabs` for `"tab"` (without it, `"tab"` docks at the bottom), and where DevTools open. |
| `size`, `minimumSize`, `minimumPageSize`, `dockSize` | Docked height or width (the splitter changes it; default 320), the minimums both sides keep, and the extent in use (0 when nothing is docked). |
| `windowSize`, `showHeader`, `frontendDelegate` | Size of a new DevTools window; the docked header (dock bottom / right / undock / close buttons); the `Component` each frontend is made from (a `CefWebView`). |
| `frontend`, `docked`, `entries`, `pageItem`, `dockItem` | The docked frontend of `view`; whether there is one; `[{ view, frontend, kind, window }]` for every open DevTools; the page and docked areas. |
| `show(view)`, `close(view)`, `toggle(view)`, `isOpen(view)`, `frontendFor(view)`, `inspect(x, y, view)`, `closeAll()` | `view` defaults to `view`; for a frontend view they act on what it inspects. `show` returns (and focuses) the frontend. |
| `opened(view, frontend)`, `closed(view)`, `openUrlRequested(url)` | Signals; the last one for links DevTools open in a new tab or window. |

`Browser` wraps its tabs in one (`devToolsPanel`, placement from
`devTools`) and has the actions `devtools.toggle` (F12, Ctrl+Shift+I;
rebind them through `bindings` like any action) and `devtools.inspect`
(the context menu's "Inspect"). DevTools tabs are not saved in the session
or the recently closed tabs. Closing the inspected tab (or discarding it)
closes its DevTools; closing DevTools leaves the page as it was.

**How it connects.** CEF's `ShowDevTools()` cannot be used: even with
windowless window info it opens a native, Chrome-style top-level window
(CEF 154 logs "Windowless rendering is not supported for this DevTools
window"), which off-screen rendering under the headless Ozone platform does
not have. Pointing the bundled frontend at a remote-debugging port would
work, but needs the port (`CEF_QML_REMOTE_DEBUGGING_PORT`) open to every
local process for every app. Instead the frontend
(`devtools://devtools/bundled/devtools_app.html`) is loaded in an ordinary
off-screen browser and its WebSocket is replaced, before its scripts run,
by a bridge to the inspected browser's in-process DevTools protocol
session (the one `devToolsMethod()` uses, attached to the page target with
a session of its own): no window, no port, and frontend and page can be
reloaded, discarded or closed independently.

## Remote control (Chrome DevTools Protocol)

Set `CEF_QML_REMOTE_DEBUGGING_PORT` to expose Chromium's remote-debugging
endpoint on 127.0.0.1 for any CefQml app; every `CefWebView` is a `page`
target:

```sh
CEF_QML_REMOTE_DEBUGGING_PORT=9222 QML_IMPORT_PATH=build /usr/lib/qt6/bin/qml examples/browser/main.qml &
curl -s http://127.0.0.1:9222/json/list      # one page target per view/tab
```

Connect any CDP client (Puppeteer, Playwright's `connectOverCDP`, or a raw
WebSocket as in `tests/cdp_remote.py`) to a target's `webSocketDebuggerUrl` and
use `Page.navigate`, `Runtime.evaluate`, ...; the QML side reflects the
changes as usual. Anyone on the machine can connect, so only enable it for
development or automation. Inside QML, `CefWebView.devToolsMethod()` gives the
same protocol without a port, and [DevTools](#devtools) show the inspector
without one.
