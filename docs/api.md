# `CefQml` module API


`import CefQml` (version 1.0).

## `WebView`: the engine-neutral base type

`WebView` is what a browser frame needs from any engine. `CefWebView`
(Chromium) and `ServoWebView` ([Servo](engines.md#servo-experimental)) derive from it,
so QML typed against `WebView` works with both; every component in
`CefQml.Components` is (`property WebView view`). It cannot be created
itself. `import CefQml` or `import ServoQml` provides it; both plugins share
it through `libcefqmlcore.so`, installed next to `libcef.so`.

```qml
property WebView view                       // a CefWebView or a ServoWebView
Text { text: view.title + " (" + view.engine + ")" }
Button { enabled: view.canGoBack; onClicked: view.goBack() }
Button { visible: view.supports("find"); onClicked: view.find("needle") }
```

| | |
|---|---|
| `engine` | `"chromium"`, `"servo"`, ... |
| `features`, `supports(name)` | The optional parts of `WebView` the view implements: `"find"`, `"edit"` (`copy()`, `paste()`, ...), `"history"` (`navigationHistory()`), `"stop"`, `"audio"` (`audioMuted`), `"discard"`, `"security"` (`secure`, `certificate`), `"editableFocus"`, `"contextMenu"`, `"icon"`, `"tooltip"`, `"fullscreen"`, and engine-specific ones (`CefWebView`: `"devtools"`, `"userScripts"`, `"requests"`, `"cdp"`). Calls into a missing part do nothing (`find()` reports no matches, `navigationHistory()` is empty, ...). |
| Properties | `url`, `title`, `icon`, `loading`, `loadProgress`, `canGoBack`, `canGoForward`, `hoveredUrl`, `tooltip`, `zoomFactor`, `audioMuted`, `fullscreen`, `active`, `ready`, `frameCount`, `framePath`, `discarded`, `editableFocused`, `secure`, `certificate`: as described for `CefWebView` below. |
| Methods | `goBack()`, `goForward()`, `reload()`, `reloadIgnoringCache()`, `stop()`, `navigationHistory()`, `goToHistoryEntry(i)`, `loadHtml(html)`, `runJavaScript(script)`, `evaluateJavaScript(script, callback)`, `find()`, `stopFinding()`, `copy()`, `cut()`, `paste()`, `selectAll()`, `undo()`, `redo()`, `sendMouseClick()`, `sendMouseMove()`, `sendMouseWheel()`, `sendKey()`. |
| Signals | `newWindowRequested(url, userGesture, background)`, `navigationRequested(url, userGesture, isRedirect)`, `loadStarted(url)`, `loadFailed(errorCode, errorText, failedUrl)`, `loadFinished(url, httpStatusCode)`, `consoleMessage(level, message, source, line)`, `closeRequested()`, `contextMenuRequested(x, y, linkUrl, selectedText, editable)`, `renderProcessTerminated(status, reason)`, `findResult(count, activeMatch, finalUpdate)`. |

Enum `WebView.ConsoleLevel`: `Debug`, `Info`, `Warning`, `Error` (also
reachable as `CefWebView.Error`, ...).

Engine-specific API stays on the subclass: DevTools, `devToolsMethod()`,
`userScripts` and the decision requests are `CefWebView`'s.

## `CefWebView` (Item)

A Chromium browser rendered off-screen into a Qt Quick texture; a
[`WebView`](#webview-the-engine-neutral-base-type) (`engine` `"chromium"`,
every optional feature). The browser is
created when the item is completed; it starts on an internal `about:blank`
page while user scripts are registered, then loads `url`.

| Property | Type | | Description |
|---|---|---|---|
| `url` | url | read/write | Current URL; setting it navigates. Follows in-page navigation. |
| `title` | string | read/write | Page title. Writing sets a placeholder (e.g. a restored tab's saved title) until the page reports its own. |
| `icon` | url | read/write | Favicon URL. Writable like `title`. |
| `loading` | bool | read-only | A navigation is in progress. Wait for `false` before inspecting the page. |
| `loadProgress` | real | read-only | 0..1. |
| `canGoBack`, `canGoForward` | bool | read-only | History state. |
| `hoveredUrl` | string | read-only | Link under the mouse (status text). |
| `tooltip` | string | read-only | Tooltip requested by the page. |
| `zoomFactor` | real | read/write | Page zoom, clamped to 0.25..5 (default 1). |
| `audioMuted` | bool | read/write | Mute the page. |
| `fullscreen` | bool | read-only | The page requested fullscreen (`element.requestFullscreen()`); resize the view accordingly. |
| `backgroundColor` | color | read/write | Default page background (default white). Only applies before the browser is created; use `"transparent"` for see-through pages. |
| `frameRate` | int | read/write | Maximum frames per second, 1..240 (default 60). |
| `active` | bool | read/write | `false` keeps the browser alive but stops rendering (as does `visible: false`). |
| `ready` | bool | read-only | The underlying CEF browser exists. |
| `discarded` | bool | read/write | `true` frees the browser (memory, processes) but keeps `url`, `title`, `icon`, `zoomFactor`, `audioMuted` and `userScripts`; `false` (or `reload()`) creates it again and loads `url`. Declared `true`, no browser is created until it turns `false`. Back/forward history and page state are lost; pending `devToolsMethod`/`evaluateJavaScript` calls are dropped, so re-run setup on `discardedChanged()`. |
| `frameCount` | int | read-only | Frames received so far (notifies through `frameSwapped`). |
| `framePath` | string | read-only | How frames reach the screen (see [Frame path](engines.md#frame-path)): `"image"`, `"gl-texture"` or `"external"`; `""` before the first frame. |
| `userScripts` | list&lt;string&gt; | read/write | JavaScript sources run in every new document before the page's own scripts (`Page.addScriptToEvaluateOnNewDocument`). |
| `secure` | bool | read-only | Connection security of the current page: `true` for https (or wss) with a valid certificate and no mixed content. Updated as the page loads (`securityChanged()`). |
| `certificate` | object | read-only | Certificate summary of the current page, `{}` for non-TLS pages: `{ subject, issuer, organization, validFrom, validTo (Date), errors (["date-invalid", "authority-invalid", ...]), mixedContent (bool), protocol ("TLS 1.3") }`. |
| `editableFocused` | bool | read-only | The focused element of the page takes typed text: an enabled text `<input>`, `<textarea>` or `<select>`, a `contenteditable` element or a `designMode` document (in the main frame or a same-process iframe). Tracked by focus events in the page: it is false while the view itself does not have the keyboard focus. Use it to give single-key bindings to the page only while the user is not typing (see [Link hints and keyboard browsing](components.md#link-hints-and-keyboard-browsing)). |
| `devToolsFor` | CefWebView | read/write | Makes this view the DevTools inspector of another view: it shows Chromium's DevTools frontend connected in-process to that view (no native window, no port; see [DevTools](debugging.md#devtools)). One frontend per inspected view: the newest wins. While set, `url` is the frontend's `devtools:` URL and writing `url` is ignored. `null` releases the frontend's browser. |
| `devToolsView` | CefWebView | read-only | On the inspected side: the view showing this view's DevTools, or `null`. |
| `hasDevTools` | bool | read-only | `devToolsView` is set. |
| `devToolsConnected` | bool | read-only | On the frontend side: the frontend is connected to the inspected page (false while either side loads or is discarded). |

Enum `CefWebView.ConsoleLevel` is `WebView.ConsoleLevel`: `Debug`, `Info`, `Warning`, `Error`.

| Method | Description |
|---|---|
| `goBack()`, `goForward()` | Navigate history. |
| `list navigationHistory()` | The back/forward list, oldest first: `[{ url, title, displayUrl, httpStatusCode, current, time }]` (`time`: a `Date`, when loaded). Empty without a browser. |
| `bool goToHistoryEntry(int index)` | Go to entry `index` of `navigationHistory()`. |
| `reload()`, `reloadIgnoringCache()`, `stop()` | |
| `loadHtml(string html)` | Load an HTML string (as a `data:` URL). |
| `runJavaScript(string script)` | Fire-and-forget JavaScript in the main frame. |
| `evaluateJavaScript(string script, function callback(result, error))` | Evaluate in the main frame; promises are awaited and the result must be JSON-serializable. On failure `result` is `undefined` and `error` is a message. |
| `int devToolsMethod(string method, object params = {}, function callback(result, error))` | Call any [Chrome DevTools Protocol](https://chromedevtools.github.io/devtools-protocol/) method. Calls made before the browser exists are queued. Returns the message id. |
| `closeDevTools()` | Closes this view's DevTools: the frontend is released and emits `closeRequested`. The page keeps running; breakpoints, highlights and other DevTools state go with the session. |
| `inspectElementAt(real x, real y)` | Reveals the element at (x, y) (item coordinates) in the Elements panel of this view's DevTools; they must be open or opened right after (it applies once the frontend connects). |
| `find(string text, bool forward = true, bool matchCase = false)` | Find in page; results arrive through `findResult`. Repeat with the same text for the next match. |
| `stopFinding(bool clearSelection = true)` | |
| `copy()`, `cut()`, `paste()`, `selectAll()`, `undo()`, `redo()` | Edit commands on the focused frame (`paste()` uses the system clipboard). |
| `sendMouseClick(real x, real y, int button = Qt.LeftButton, int modifiers = 0, int clickCount = 1)` | A real, trusted click (`event.isTrusted`) at item coordinates: moves the pointer there, gives the view the keyboard focus and presses and releases `button` (`Qt.LeftButton`, `Qt.MiddleButton`, `Qt.RightButton`) `clickCount` times with `modifiers` (`Qt.KeyboardModifier` flags). A middle click on a link emits `newWindowRequested` with `background` true (Shift+middle: false). |
| `sendMouseMove(real x, real y, int modifiers = 0)` | Moves the pointer (hover, `mouseover`). |
| `sendMouseWheel(real x, real y, int deltaX, int deltaY, int modifiers = 0, bool pixels = false)` | Wheel at item coordinates; deltas as `QWheelEvent.angleDelta` (120 per notch), or pixels. |
| `sendKey(int key, int modifiers = 0, string text = "")` | Presses and releases `key` (a `Qt.Key`) in the focused element; `text` defaults to the key's character for printable keys without Ctrl/Alt/Meta. |

| Signal | Description |
|---|---|
| `urlChanged()`, `titleChanged()`, `iconChanged()`, `loadingChanged()`, `loadProgressChanged()`, `navigationStateChanged()` (`canGoBack`/`canGoForward`), `hoveredUrlChanged()`, `tooltipChanged()`, `zoomFactorChanged()`, `audioMutedChanged()`, `fullscreenChanged()`, `backgroundColorChanged()`, `frameRateChanged()`, `activeChanged()`, `readyChanged()`, `userScriptsChanged()`, `discardedChanged()`, `editableFocusedChanged()`, `securityChanged()` (`secure`/`certificate`), `devToolsForChanged()`, `devToolsChanged()` (`devToolsView`/`hasDevTools`), `devToolsConnectedChanged()` | Property notifications. |
| `navigationRequested(url url, bool userGesture, bool isRedirect)` | Emitted synchronously before a main-frame navigation sends its request (also for each redirect and for loads started by the host), so a handler can prepare per-site state, e.g. `Cef.setContentSetting()` for the target (`WebTabs` calls `SiteSettings.apply()` here). Not emitted for same-document navigations. |
| `frameSwapped()` | A new frame was rendered. |
| `loadStarted(url url)` | A main-frame load (a new document) started. Not emitted for same-document navigations (`#fragment`, `history.pushState`). |
| `loadFinished(url url, int httpStatusCode)` | Main frame finished loading. Chromium's error page for a failed load emits it too (after `loadFailed`). |
| `loadFailed(int errorCode, string errorText, url failedUrl)` | Main frame failed to load (Chromium `net::Error` code). |
| `newWindowRequested(url url, bool userGesture, bool background)` | `target=_blank`, `window.open()`, middle click, ... If nothing is connected, the URL opens in this view. |
| `closeRequested()` | The page called `window.close()`. A DevTools frontend (`devToolsFor`) also emits it when its DevTools go away: `closeDevTools()`, a newer frontend for the same view, or the inspected browser closing (tab closed or discarded). |
| `consoleMessage(int level, string message, string source, int line)` | `console.*` output of the page (`level` is a `ConsoleLevel`). |
| `contextMenuRequested(real x, real y, url linkUrl, string selectedText, bool editable)` | Right click, in item coordinates. Chromium's own menu is never shown; draw your own (see `ContextMenu`). |
| `renderProcessTerminated(int status, string reason)` | The renderer crashed or was killed; `reload()` to recover. |
| `devToolsEvent(string method, var params)` | DevTools protocol events (enable the domain first, e.g. `devToolsMethod("Network.enable")`). |
| `findResult(int count, int activeMatch, bool finalUpdate)` | Result of `find()`; `activeMatch` is 1-based. |
| `javaScriptDialogRequested(CefJavaScriptDialog dialog)` | `alert`/`confirm`/`prompt`/`onbeforeunload`. Unhandled: dismissed. |
| `permissionRequested(CefPermissionRequest request)` | Camera, microphone, geolocation, notifications, ... Unhandled: denied. |
| `fileDialogRequested(CefFileDialogRequest request)` | `<input type=file>`, `showOpenFilePicker()`, ... Unhandled: canceled. |
| `downloadRequested(CefDownload download)` | A download starts. Unhandled: saved to the user's download directory. |

Request objects are owned by C++; QML may keep references while a request is
pending. Each must be answered once; further calls are ignored.

## `CefJavaScriptDialog`

| Member | Description |
|---|---|
| `type` | `CefJavaScriptDialog.Alert`, `Confirm`, `Prompt` or `BeforeUnload`. |
| `message`, `defaultText` (prompt), `origin` (url), `isReload` (beforeunload) | Read-only. |
| `handled` | Answered (or dismissed by Chromium). |
| `accept(string text = "")` | OK / Leave; `text` is the `prompt()` result. |
| `reject()` | Cancel / Stay. |
| signal `closed()` | Chromium dismissed the dialog itself (e.g. the page navigated): hide your UI. |

## `CefPermissionRequest`

| Member | Description |
|---|---|
| `origin` | url of the requesting page. |
| `permissions` | Human-readable names, e.g. `["camera", "microphone"]`. |
| `handled` | |
| `grant()`, `deny()` | |
| `dismiss()` | Close without deciding (the page may ask again later). |
| signal `closed()` | Chromium withdrew the request. |

## `CefFileDialogRequest`

| Member | Description |
|---|---|
| `mode` | `CefFileDialogRequest.Open`, `OpenMultiple`, `OpenFolder` or `Save`. |
| `title`, `defaultPath` | |
| `acceptFilters` | MIME types and/or extensions, e.g. `["image/*", ".pdf"]`. |
| `nameFilters` | The same as Qt file-dialog name filters, e.g. `["Files (*.png *.pdf)"]`. |
| `handled` | |
| `accept(list<string> files)` | Local paths or `file://` URLs (a single string works too). |
| `reject()` | Cancel. |

## `CefDownload`

| Member | Description |
|---|---|
| `id`, `url`, `suggestedFileName`, `mimeType` | Constant. |
| `state` | `CefDownload.Pending`, `InProgress`, `Paused`, `Complete`, `Canceled` or `Interrupted`. |
| `path`, `receivedBytes`, `totalBytes` (-1 if unknown), `progress` (0..1, -1 if unknown), `speed` (bytes/s) | Updated through `updated()`. |
| `accept(string path = "")` | Start saving. `path` may be a file, a directory, a `file://` URL or empty (download directory + suggested name). |
| `cancel()`, `pause()`, `resume()` | |
| `remove()` | Forget a finished download (removes it from `Cef.downloads`). |
| signals `updated()`, `finished()` | |

Downloads outlive the view that started them; all of them are listed in
`Cef.downloads`.

## `Cef` (singleton)

| Member | Description |
|---|---|
| `version` | CEF version, e.g. `"154.0.34"`. |
| `chromiumVersion` | e.g. `"154.0.8037.98"`. |
| `runtimeDir` | Directory of the loaded `libcef.so` (helper, resources, locales). |
| `profileDir` | Chromium profile directory in use (cookies, cache, local storage): `CEF_QML_CACHE_DIR`, the default profile, or a temporary one when another process holds it. Valid before the first view exists. |
| `temporaryProfile` | `profileDir` is a temporary fallback (another process holds the configured profile). `SessionStore` does not write then. |
| `dataDir` | Directory for the app's own data (`JsonStore` files): `<configured profile>/cefqml`, apart from Chromium's files. Unlike `profileDir` it never falls back to a temporary directory, so a second instance shares it. |
| `downloads` | All `CefDownload`s of this process, oldest first (`downloadsChanged()`). |
| `urlFromUserInput(string text)` | What an address bar does with typed text: `"example.com"` → `https://example.com`, `"/tmp/x.html"` → file URL, `"localhost:8080"` → `http://localhost:8080`. Returns an invalid (empty) URL for text that is not an address (e.g. a search query). |
| `copyToClipboard(string text)` | |
| `environment(string name)` | Value of an environment variable (`""` if unset). |
| `bool setContentSetting(url url, string type, string value)` | Chromium's own content settings (profile-wide, persisted by Chromium in the profile): sets the exception for the origin of `url`, or the default when `url` is empty. `type` is one of `contentSettingTypes` (`"javascript"`, `"images"`, `"popups"`, `"notifications"`, `"geolocation"`, `"camera"`, `"microphone"`, ...); `value` is `"allow"`, `"block"`, `"ask"`, `"session-only"` (cookies) or `"default"` (removes the exception). JavaScript and images apply to documents loaded afterwards. `false` for an unknown type or value. Most apps use `SiteSettings` instead. |
| `string contentSetting(url url, string type)` | The effective value for `url` (`"allow"`, `"block"`, `"ask"`, ...). |
| `contentSettingTypes` | The type names accepted above. |

## `JsonStore`

A JSON document persisted to a file: the storage primitive behind
`UserScriptStore`, and meant for any app state (bookmarks, settings, ...).
Browsing history has its own store, `HistoryStore`.

```qml
JsonStore {
    id: prefs
    path: "prefs.json"              // -> Cef.dataDir + "/prefs.json"
    data: ({ theme: "dark" })       // default while the file does not exist
}
// prefs.get("theme"), prefs.set("theme", "light"), prefs.data = { ... }
```

| Member | Description |
|---|---|
| `path` | File to use. Relative paths resolve under `Cef.dataDir`; absolute paths and `file:` URLs are used as they are. Empty: in-memory only. Changing it saves pending changes to the old file, then loads the new one. |
| `filePath` | Resolved absolute path (read-only). |
| `data` | The document: an object or an array. Read when the component completes; while the file does not exist, the value assigned in QML is the default (it is not written until something changes). Mutating it in place (`data.x = 1`) changes a copy: assign a new value or use `set()`/`remove()`. |
| `loaded` | The file was read, or found missing or unreadable (read-only). |
| `dirty` | Changes not written yet (read-only). |
| `autoSave` | Write changes `saveDelay` ms (default 500) after the last one (default `true`). Pending changes are always written when the store is destroyed and when the application quits. |
| `errorString` | Last load or save error, `""` after a successful one (read-only). |
| `bool save()` | Write now (atomically: `QSaveFile`, so a crash leaves the old or the new file). |
| `bool reload()` | Discard unsaved changes and read the file again. |
| `get(key, default)`, `set(key, value)`, `remove(key)`, `keys()` | Helpers for object documents. |
| signals `saved()`, `error(string message)` | |

A file that is not valid JSON is copied to `<file>.corrupt`, reported through
`errorString`/`error()`, and the store goes on with its default; the next
save replaces the broken file. Each file should have one `JsonStore` at a
time: two stores (or two processes) writing the same file do not merge, the
last write wins.

## `HistoryStore` and `HistoryModel`

Browsing history: one entry per URL with its title, favicon, visit and typed
counts and first/last visit times, persisted as JSON under `Cef.dataDir`. The
`Browser` creates one by default; give your own `WebTabs` one with
`historyStore`, or `attach()` single views.

```qml
HistoryStore {
    id: history
    path: "history.json"                    // default; "" keeps it in memory
    maxEntries: 20000; maxAgeDays: 90       // pruning (0 = no limit)
    ignoreUrl: url => url.startsWith("https://intranet/")
}
WebTabs { historyStore: history }           // records every tab
// history.search("news", 8)  -> [{ url, title, icon, visitCount, typedCount, lastVisit, score, ... }]
// history.inlineCompletion("exa") -> { text: "example.com/", completion: "mple.com/", url: "https://example.com/" }
```

A visit is recorded when a page finishes loading (titles and favicons that
arrive later update the entry). Error pages, reloads (only the time is
refreshed), `about:`/`chrome:`/`devtools:`/`javascript:`/`blob:`/`view-source:`
URLs, URLs longer than `maxUrlLength` and those `ignoreUrl` rejects are not
counted; `history.pushState()` navigations are, `#fragment` changes are not.
The store is a list model (newest first) for history UIs.

| Member | Description |
|---|---|
| `path`, `filePath` | As for `JsonStore` (default `"history.json"`). The file is written atomically, `saveDelay` ms (default 1000) after the last change, at destruction and at application quit. |
| `enabled` | `false`: nothing is recorded and `search()`/`inlineCompletion()` return nothing. |
| `recording` | `false` (private mode): attached views record nothing (and `recordVisit()` refuses), but searching existing history still works. |
| `maxEntries`, `maxAgeDays` | Limits (default 20000 entries, 90 days; 0 disables). The least recently visited entries go first; changing a limit prunes right away. |
| `maxUrlLength`, `ignoredSchemes`, `ignoreUrl` | What is never recorded (default 4096 characters; the schemes above; `function(url) -> bool`). |
| `count`, `loaded`, `errorString` | Read-only. |
| model roles | `url`, `title`, `icon`, `visitCount`, `typedCount`, `firstVisit`, `lastVisit` (ms since the epoch), `day` (`"yyyy-MM-dd"` local, for `ListView` sections), `host`. |
| `recordVisit(url, { title, icon, typed, time, reload })` | Record a visit by hand (`time`: ms or `Date`). Returns `false` if the URL is ignored. |
| `setTitle(url, title)`, `setIcon(url, icon)` | Update an entry. |
| `contains(url)`, `entry(url)`, `get(row)` | Look up (plain objects; `entry` returns `undefined` for unknown URLs). |
| `remove(url)`, `clear(since)` | Delete one entry; delete everything, or the entries last visited at or after `since` (ms or `Date`). `clear` writes the file immediately and returns the number removed. |
| `search(text, limit)` | Entries whose URL or title contain every word of `text`, ranked by frecency (visits + 2 x typed visits, weighted by recency: 100 within 4 days, 70 within 2 weeks, 50 within a month, 30 within 90 days, then 10), x4 when the text is a prefix of the host or of the URL without scheme and `www.`, x1.5 per word matching at a word start. Empty text: the most frecent entries. |
| `inlineCompletion(text)` | What an address bar completes `text` to: the most frecent host (`"exa"` -> `"example.com/"`), a full URL once the text contains a `/`, or for other schemes (`data:`, `file:`) the full URL. The typed part keeps its case; `undefined` when nothing matches or the text has spaces. |
| `frecency(url)` | The ranking score without the text boosts. |
| `attach(view)`, `detach(view)`, `isAttached(view)` | Track a `CefWebView`. |
| `markTyped(view)` | The view's next navigation (within 30 s) was typed by the user: counts towards `typedCount`. |
| `normalizeUrl(url)`, `isRecordable(url)` | The key used for a URL (encoded form); whether it would be recorded. |
| `save()`, `reload()` | Write now; read the file again. |
| signals `visited(string url)`, `saved()` | |

`HistoryModel` filters a store for history pages: `store`, `filterText` (every
word must occur in the URL or title), `count`, `get(row)`; rows keep the
store's newest-first order.

Why C++ instead of a `JsonStore`: history grows to tens of thousands of
entries and is searched on every keystroke in the address bar. A hash plus a
time-sorted list with cached lowercase strings keeps lookups O(1) and a search
over 5000 entries in a few milliseconds, without converting the whole data
set between JavaScript and `QVariant` on every change. The file is still
plain JSON (`{ "version": 1, "entries": [...] }`). Like `JsonStore`, use one
store per file: several `Browser` windows should share one `historyStore`.

## `BookmarkStore` and `BookmarkModel`

Bookmarks: a tree of folders and bookmarks persisted as JSON under
`Cef.dataDir`. Two built-in folders, `"bar"` ("Bookmarks bar", where new
bookmarks go by default) and `"other"` ("Other bookmarks"), sit under the
hidden root `"root"`; they cannot be removed, moved or renamed. Every node
has an `id` (a string), `title`, `dateAdded` / `dateModified` (ms since the
epoch), `parent` (folder id) and `position` (index in the folder);
bookmarks also have `url` and `icon`. The `Browser` creates one by default
(`browser.bookmarkStore`); no view needs to be attached.

```qml
BookmarkStore { id: bookmarks }                       // Cef.dataDir/bookmarks.json
// bookmarks.toggle(view.url, view.title)             -> true (now bookmarked)
// const f = bookmarks.addFolder("News", { folder: bookmarks.barFolder })
// const id = bookmarks.add("https://lwn.net/", "LWN", { folder: f, index: 0 })
// bookmarks.move(id, "other", 0); bookmarks.update(id, { title: "LWN.net" })
// bookmarks.search("lwn", 5)  -> [{ id, title, url, icon, parent, path: ["Other bookmarks"], score, ... }]
// bookmarks.exportFile("~/bookmarks.html"); bookmarks.importFile("~/Downloads/bookmarks.html")

// A folder as a list model (any view; rows update one by one):
ListView {
    model: BookmarkModel { store: bookmarks; folder: bookmarks.barFolder }
    delegate: Text { text: (isFolder ? "📁 " : "") + title }
}
// Bindings that call functions re-evaluate through `revision`:
// starred: (bookmarks.revision, bookmarks.isBookmarked(view.url))
```

| Member | Description |
|---|---|
| `path`, `filePath`, `loaded`, `errorString` | As for `HistoryStore` (default `"bookmarks.json"`; `""` keeps bookmarks in memory). Written atomically `saveDelay` ms (default 500) after the last change, at destruction and at application quit. |
| `count`, `folderCount`, `revision` | Bookmarks / user folders; `revision` increments on every change. |
| `rootFolder`, `barFolder`, `otherFolder`, `defaultFolder` | `"root"`, `"bar"`, `"other"`; where `add()` / `toggle()` put bookmarks without a `folder` option (default `"bar"`). |
| `add(url, title, { folder, index, icon, dateAdded })` | Adds a bookmark (`index`: position, default the end); returns its id, or `""` for an invalid URL or folder. |
| `addFolder(title, { folder, index })` | Adds a folder; returns its id. |
| `remove(id)`, `update(id, { title, url, icon })`, `move(id, folder, index)` | `remove` takes a folder's contents with it; `move`'s `index` is the position afterwards (-1: the end); folders cannot move into themselves. |
| `isBookmarked(url)`, `bookmarksFor(url)`, `toggle(url, title, opts)` | A URL can be bookmarked in several folders; `toggle` adds one (opts as for `add`) or removes all, and returns whether the URL is bookmarked afterwards. URLs compare in their encoded form (`normalizeUrl(url)`). |
| `setIcon(url, icon)` | Sets the icon of every bookmark of the URL (e.g. from `view.icon`). |
| `search(text, limit, folder)` | Bookmarks whose title or URL contain every word of `text`, best first (title and host prefixes and word starts rank higher); empty text: the newest. `folder` limits it to a subtree. |
| `get(id)`, `children(folder)`, `contains(id)`, `isFolder(id)`, `isAncestor(a, id)` | Lookup. `get` returns `{ id, type ("folder"/"bookmark"), isFolder, title, url, icon, dateAdded, dateModified, parent, position, childCount, path }` (`path`: titles of the folders above it) or `undefined`. |
| `folders(folder)`, `urls(folder)` | All folders below `folder` (default: both built-in ones) depth first with a `depth`; all bookmark URLs below a folder (for "open all in tabs"). |
| `clear()` | Removes everything but the built-in folders. |
| `exportHtml(folder)`, `exportJson(folder)` | The Netscape bookmark file every browser imports, or JSON (`{ version, roots: [...] }`); the whole tree or one folder. |
| `importHtml(html, { folder, replace })`, `importJson(json, opts)` | Import a Netscape file, this store's JSON or Chrome's `Bookmarks` file. By default the file's toolbar folder goes into the bookmarks bar and the rest into "Other bookmarks"; `folder` puts everything into one folder, `replace` clears first. Existing bookmarks (same URL in the same folder) are skipped and same-named folders merged, so importing twice adds nothing. Returns `{ ok, bookmarks, folders, skipped, error }`. |
| `importFile(file, opts)`, `exportFile(file, format, folder)` | The same with a file (path, `~/...` or `file:` URL); the format is JSON when the file starts with `{` / the extension is `.json`, else HTML. |
| `save()`, `reload()` | Write now; read the file again. |
| signals `added(id)`, `removed(id, parentId, index)`, `moved(id, oldParent, oldIndex, newParent, newIndex)`, `updated(id)`, `imported(bookmarks, folders)`, `changed()`, `saved()` | `changed()` follows every operation (once for imports, `clear()` and `reload()`). |

`BookmarkModel` is a folder as a list model: `store`, `folder`,
`recursive` (the whole subtree, depth first, e.g. a folder tree with
`foldersOnly`), `filterText` (bookmarks of the subtree matching every word,
flat), `count`, `get(row)`, `indexOf(id)`. Roles: `nodeId` (`id` is
reserved in QML delegates), `type`, `isFolder`, `title`, `url`, `icon`,
`dateAdded`, `dateModified`, `parentId`, `position`, `childCount`, `depth`,
`path`. Rows are inserted, removed and moved one by one, so views keep
their delegates and scroll position.

Why C++ instead of a `JsonStore`: `isBookmarked(url)` runs in bindings on
every navigation of every tab and the address bar searches bookmarks on
every keystroke; bars, menus and the manager want per-folder models that
update row by row; tree operations (moves between folders, cycle checks,
merging imports) and parsing Netscape HTML are easier to get right and fast
over a node tree with an id map, a URL hash and cached lowercase strings
than over a JSON document converted between JavaScript and `QVariant` on
every change. The file is still plain JSON (`{ "version": 1, "roots": [...]
}`), written atomically and debounced like `JsonStore`'s. Use one store per
file: several `Browser` windows should share one `bookmarkStore`.

## `SiteSettings` and `SiteSettingsModel`

Per-site settings: a value per key for each site scope, persisted as JSON
under `Cef.dataDir` (`site-settings.json`; `{ "version": 1, "sites": {
scope: { key: value } } }`). `WebTabs` enforces them in every tab
(`siteSettings`), and `Browser` creates one by default
(`browser.siteSettings`). See [Site settings](components.md#site-settings) for the UI.

```qml
SiteSettings { id: sites }                              // Cef.dataDir/site-settings.json
WebTabs { id: tabs; siteSettings: sites }                // enforces them in every tab

sites.set("https://example.com", "camera", "allow")     // an origin
sites.set("[*.]example.org", "javascript", "block")      // a domain and its subdomains
sites.set("*", "zoom", 1.25)                             // the default for every site
sites.effective("https://a.example.org/x", "javascript") // "block"
sites.scopeFor("https://a.example.org/x", "javascript")  // "[*.]example.org"
sites.reset("https://example.com")                       // forget the site
```

**Scopes**, most specific first; a lookup goes through them per key, so an
origin that only stores `zoom` still gets `javascript` from a matching
pattern:

| Scope | Matches |
|---|---|
| `"https://example.com:8443"` | That origin (scheme, host, port). Any URL passed as a scope is reduced to its origin; default ports are dropped. |
| `"example.com"` | That host, any scheme and port. |
| `"[*.]example.com"` | The host and all its subdomains; the longest matching domain wins. |
| `"*"` | Every site (the default). |

**Keys**; other keys may hold any JSON value (your app's own per-site
settings), they are stored and looked up the same way:

| Key | Values | Built-in default | Enforced by `WebTabs` through |
|---|---|---|---|
| `zoom` | 0.25..5 | 1 | the views' `zoomFactor` (`zoomPolicy: "origin"`) |
| `javascript`, `images` | `"allow"`, `"block"` | `"allow"` | Chromium content settings, from the next document |
| `popups` | `"allow"`, `"block"` (pop-ups without a user gesture) | `"block"` | Chromium's pop-up blocker |
| permission names, as in `CefPermissionRequest.permissions` (`camera`, `microphone`, `geolocation`, `notifications`, `clipboard`, `midi-sysex`, ...) | `"allow"`, `"block"`, `"ask"` | `"ask"` | answering `permissionRequested` before it reaches you, and Chromium content settings (for `navigator.permissions.query()`) |

| Member | Description |
|---|---|
| `path` | File to use (default `"site-settings.json"`). Relative paths resolve under `Cef.dataDir`; `""` keeps the settings in memory. |
| `filePath`, `loaded`, `count`, `errorString` | Read-only. |
| `revision` | Incremented on every change; mention it in a binding to re-evaluate lookups (`sites.revision, sites.effective(url, "camera")`). |
| `contentSettings` | Push `javascript`, `images`, `popups` and permission decisions into Chromium's content settings (default `true`). `false`: the store only answers lookups; `WebTabs` still answers permission requests and restores zoom. |
| `saveDelay` | Debounce of the automatic save in ms (default 500). Pending changes are written when the store is destroyed and when the application quits. |
| `get(scope, key)` | The value stored for exactly this scope, or `undefined`. |
| `settings(scope)` | All values of a scope as an object (`{}` if none). |
| `bool set(scope, key, value)` | Stores a value; `undefined` or `null` removes it. `false` (and a warning) for an invalid scope or a value a built-in key does not accept. |
| `bool reset(scope, key)` | Removes one key of a scope, or the whole scope without `key`. |
| `clear()` | Removes everything. |
| `origins()`, `contains(scope)`, `get(row)` | Scopes with settings (model order); `get(row)` is `{ scope, name, kind, settings, keys }`. |
| `effective(url, key)` | The value that applies to `url`: from the most specific scope that has the key, else the built-in default. |
| `scopeFor(url, key)` | The scope that decides (`""`: the built-in default). |
| `defaultValue(key)`, `isPermission(key)` | |
| `decide(url, permissions)` | For a permission request: `"block"` if any permission is blocked, `"allow"` if all are allowed, else `"ask"`. |
| `originOf(url)`, `normalizeScope(scope)` | `"scheme://host[:port]"` of a URL (`""` for `data:`, `about:`, ...; `"file://"` for files); the canonical form of a scope (`""` if it is none). |
| `apply(url)` | Writes the content settings for the origin of `url` into Chromium. `WebTabs` calls it from `navigationRequested`, before the page loads; later changes are pushed again for every origin applied. |
| `save()`, `reload()` | |
| signals `changed(scope, key)` (`key` `""`: a whole scope was reset; `scope` `""`: everything changed), `saved()` | |

The store is a list model of its scopes, sorted by host with `"*"` first:
roles `scope`, `name` (the host, for display), `kind` (`"origin"`,
`"host"`, `"pattern"` or `"default"`), `settings` and `keys`.
`SiteSettingsModel { store: sites; filterText: search.text }` filters it by
scope and key names (`count`, `get(row)`).

Why C++ and not a `JsonStore`: lookups (pattern matching) run synchronously
for every navigation and permission request, and enforcement writes
Chromium's content settings through `CefRequestContext`, which is only
reachable from C++. Like the other stores, use one `SiteSettings` per file:
several `Browser` windows should share one `siteSettings`.

## `HotReload` (Item)

Loads a QML file and reloads it whenever QML/JS files under its directory (or
`watchPaths`) change. The loaded item fills the `HotReload`. CEF is
initialized once per process and unaffected by reloads, so web views in the
reloaded content simply start again.

| Member | Description |
|---|---|
| `source` | url of the QML file to load (relative to the file declaring the `HotReload`). |
| `watch` | Reload on changes (default `true`). |
| `watchPaths` | Extra files/directories to watch (paths or `file:` URLs). |
| `delay` | Debounce between the last change and the reload, in ms. |
| `item` | The loaded item (read-only). |
| `errorString` | Load error, shown in place of the content (read-only). |
| `generation` | Increments on every (re)load (read-only). |
| `state` | Arbitrary map kept across reloads. |
| `reload()` | Reload on the next event loop iteration (safe to call from the loaded content). |
| signals `aboutToReload()` (save state here), `reloaded()`, `failed(string errorString)` | |

Inside the loaded content, the context property `hotReload` refers to the
`HotReload` object.
