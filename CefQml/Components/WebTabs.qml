import QtQuick
import CefQml

// Non-visual tab manager: owns one WebView per tab, stacked in this item,
// with only the current one visible (hidden tabs stop rendering). Background
// tabs can be discarded (discard(), or restore() with `lazy`): they keep
// their URL, title and icon but have no browser until they are selected.
//
//   WebTabs { id: tabs; anchors.fill: parent; Component.onCompleted: openTab("https://example.com") }
//   tabs.currentView.goBack()
Item {
    id: tabs

    // WebView objects in tab order. Reassigned on every change.
    property var views: []
    readonly property int count: views.length
    property int currentIndex: -1
    readonly property WebView currentView:
        currentIndex >= 0 && currentIndex < views.length ? views[currentIndex] : null

    property url homeUrl: "about:blank"
    // Instantiated for each Chromium tab; must be (or derive from) CefWebView.
    property Component viewDelegate: Component { CefWebView {} }

    // Web engines. Each tab gets one when it opens: `engine` in openTab()'s
    // properties ("chromium", "servo", "webkit", ...), else engineFor(url), else
    // defaultEngine. setEngine() moves an open tab to another engine.
    property string defaultEngine: "chromium"
    // (url) => engine name, or "" for defaultEngine: per-site rules, e.g.
    //   engineFor: url => url.toString().startsWith("https://servo.org") ? "servo" : ""
    property var engineFor: null
    // Delegates by engine name ({ servo: Component { ServoWebView {} } }).
    // "chromium" is viewDelegate. The built-in engines need no entry: they
    // are created from their QML module (ServoQml, WebKitQml) when it is installed.
    property var viewDelegates: ({})
    // Engines that can open tabs here, "chromium" first.
    readonly property var availableEngines: (viewDelegates, _engineList())
    // Built-in engines that are not part of CefQml: name -> QML module.
    readonly property var _builtinEngines: ({ servo: ["ServoQml", "ServoWebView"],
                                              webkit: ["WebKitQml", "WebKitWebView"] })
    property var _builtinDelegates: ({})
    // target=_blank / window.open / middle click open a tab next to the opener.
    property bool openPopupsInNewTabs: true
    // Close the tab when the page calls window.close().
    property bool closeOnRequest: true
    // Userscripts injected into every tab (a UserScriptStore), or null.
    // Tabs opened afterwards get them before their first page; tabs that
    // are already open from their next document on.
    property var userScriptStore: null
    property var _attachedStore: null
    onUserScriptStoreChanged: {
        if (_attachedStore) for (const v of views) _attachedStore.detach(v)
        _attachedStore = userScriptStore
        if (userScriptStore) for (const v of views) userScriptStore.attach(v)
    }
    // A HistoryStore that records every tab's visits (null: none).
    property var historyStore: null
    property var _attachedHistory: null
    onHistoryStoreChanged: {
        if (_attachedHistory) for (const v of views) _attachedHistory.detach(v)
        _attachedHistory = historyStore
        if (historyStore) for (const v of views) historyStore.attach(v)
    }
    Component.onCompleted: {
        _attachedStore = userScriptStore
        _attachedHistory = historyStore
    }

    // A SiteSettings that every tab follows, or null:
    // - remembered permission decisions ("allow" / "block") answer requests
    //   before permissionRequested is emitted; "ask" goes on to
    //   permissionRequested when interceptPermissions is set, else the
    //   request is dismissed
    // - "javascript", "images", "popups" and permission decisions are pushed
    //   into Chromium before every navigation (SiteSettings.apply)
    // - with zoomPolicy "origin", zoom is remembered per site
    property var siteSettings: null
    // "origin": a tab takes its site's zoom on every navigation, and zooming
    // a tab stores the zoom for its site and applies it to the site's other
    // tabs (as Chrome does). "tab": every tab keeps its own zoomFactor
    // across navigations; the store is not used for zoom.
    property string zoomPolicy: "origin"
    property bool _applyingZoom: false
    property bool _storingZoom: false
    onSiteSettingsChanged: _syncSiteSettings()
    onZoomPolicyChanged: _syncSiteSettings()

    function _syncSiteSettings() {
        for (const v of views) {
            if (siteSettings) siteSettings.apply(v.url)
            _restoreZoom(v, v.url)
        }
    }
    function _restoreZoom(view, url) {
        if (!siteSettings || zoomPolicy !== "origin" || _storingZoom) return
        // Pages without an origin of their own (about:, data:) keep the
        // tab's zoom.
        if (!siteSettings.originOf(url)) return
        const z = Number(siteSettings.effective(url, "zoom"))
        if (!(z > 0) || Math.abs(z - view.zoomFactor) < 1e-6) return
        _applyingZoom = true
        view.zoomFactor = z
        _applyingZoom = false
    }
    function _storeZoom(view) {
        if (_applyingZoom || !siteSettings || zoomPolicy !== "origin") return
        const origin = siteSettings.originOf(view.url)
        if (!origin) return
        const zoom = view.zoomFactor
        _storingZoom = true
        // Store nothing when the zoom is what the site gets anyway (default,
        // host or pattern scope).
        siteSettings.reset(origin, "zoom")
        if (Math.abs(Number(siteSettings.effective(view.url, "zoom")) - zoom) > 1e-6)
            siteSettings.set(origin, "zoom", zoom)
        _storingZoom = false
        for (const v of views)
            if (v !== view && siteSettings.originOf(v.url) === origin) _restoreZoom(v, v.url)
    }
    function _answerPermission(view, request) {
        if (siteSettings) {
            const decision = siteSettings.decide(request.origin, request.permissions)
            if (decision === "allow") { request.grant(); return }
            if (decision === "block") { request.deny(); return }
        }
        if (interceptPermissions) permissionRequested(view, request)
        else request.dismiss()
    }
    Connections {
        target: tabs.siteSettings
        ignoreUnknownSignals: true
        function onChanged(scope, key) {
            if (key === "zoom" || key === "")
                for (const v of tabs.views) tabs._restoreZoom(v, v.url)
        }
    }

    // When enabled, the matching request of every tab is forwarded through
    // the signals below instead of CEF's default handling.
    property bool interceptJavaScriptDialogs: false
    property bool interceptPermissions: false
    property bool interceptFileDialogs: false
    property bool interceptDownloads: false

    signal tabOpened(WebView view, int index)
    signal tabClosed(WebView view, int index)
    // setEngine() replaced `oldView` (destroyed right after) with `view`.
    signal tabReplaced(WebView oldView, WebView view, int index)
    signal lastTabClosed()
    // Tabs, order or current tab changed, or a tab's url, title, icon,
    // zoomFactor, audioMuted or discarded state (persist with urls(), or
    // let a SessionStore do it).
    signal sessionChanged()

    signal javaScriptDialogRequested(CefWebView view, CefJavaScriptDialog dialog)
    signal permissionRequested(CefWebView view, CefPermissionRequest request)
    signal fileDialogRequested(CefWebView view, CefFileDialogRequest request)
    signal downloadRequested(CefWebView view, CefDownload download)
    signal contextMenuRequested(WebView view, real x, real y, url linkUrl, string selectedText, bool editable)

    onCurrentIndexChanged: {
        _updateVisibility()
        sessionChanged()
    }

    function indexOf(view) { return views.indexOf(view) }

    // Opens `url` in a new tab at `index` (default: end) and returns its view.
    // `properties` are set on the new view, e.g. { discarded: true, title:
    // "Placeholder" } for a tab that only loads once selected.
    function openTab(url, background, index, properties) {
        const view = _create(url, properties)
        if (!view) return null
        const list = views.slice()
        const at = index === undefined || index < 0 || index > list.length ? list.length : index
        list.splice(at, 0, view)
        views = list
        if (!background || currentIndex < 0)
            currentIndex = at
        else if (at <= currentIndex)
            currentIndex++
        _updateVisibility()
        tabOpened(view, at)
        sessionChanged()
        return view
    }

    function closeTab(index) {
        if (index === undefined) index = currentIndex
        if (index < 0 || index >= views.length) return
        const list = views.slice()
        const view = list.splice(index, 1)[0]
        let next = currentIndex
        if (index < currentIndex || (index === currentIndex && index === list.length))
            next = currentIndex - 1
        views = list
        currentIndex = list.length === 0 ? -1 : Math.max(0, next)
        _updateVisibility()
        tabClosed(view, index)
        view.destroy()
        sessionChanged()
        if (list.length === 0) lastTabClosed()
    }

    function moveTab(from, to) {
        if (from === to || from < 0 || to < 0 || from >= views.length || to >= views.length) return
        const current = currentView
        const list = views.slice()
        list.splice(to, 0, list.splice(from, 1)[0])
        views = list
        currentIndex = list.indexOf(current)
        sessionChanged()
    }

    function closeAll() {
        while (views.length > 0) closeTab(views.length - 1)
    }

    // Frees the browser of background tab `index` (see CefWebView.discarded):
    // it keeps its URL, title and icon and loads again when selected (or
    // navigated, or reloaded). Back/forward history and page state are lost.
    // Returns false for the current tab or one already discarded.
    function discard(index) {
        const view = index >= 0 && index < views.length ? views[index] : null
        if (!view || index === currentIndex || view.discarded) return false
        view.discarded = true
        return true
    }

    // True if tabs can use `engine` (its module is installed).
    function engineAvailable(engine) { return !!_delegateFor(engine) }

    // Reopens tab `index` (default: the current one) in `engine`, at the
    // same place, keeping its URL, title, icon and zoom (back/forward history
    // and page state are lost), and returns the new view; null if the engine
    // is not available. The old view is destroyed (tabReplaced).
    function setEngine(index, engine) {
        if (index === undefined || index === null || index < 0) index = currentIndex
        const old = index < views.length ? views[index] : null
        if (!old || !engine) return null
        if (old.engine === engine) return old
        if (!engineAvailable(engine)) {
            console.warn("WebTabs: engine not available:", engine)
            return null
        }
        const props = { engine: engine }
        if (old.title) props.title = old.title
        if (old.icon.toString() !== "") props.icon = old.icon
        if (old.zoomFactor !== 1) props.zoomFactor = old.zoomFactor
        const view = _create(old.url, props)
        if (!view) return null
        const list = views.slice()
        list[index] = view
        views = list
        _updateVisibility()
        tabReplaced(old, view, index)
        old.destroy()
        sessionChanged()
        return view
    }

    // URLs of all tabs, for session persistence.
    function urls() { return views.map(v => v.url.toString()) }

    // Replaces all tabs with `entries`, selecting `current`, and returns the
    // new views. Entries are URLs or { url, title, icon, zoom, muted, engine }
    // objects (title and icon are shown until the page provides its own).
    // `options`:
    //   lazy: background tabs start discarded, so only the current tab loads
    //   append: keep the existing tabs and add these after them
    function restore(entries, current, options) {
        options = options || {}
        if (!options.append) {
            const old = views.slice()
            views = []
            currentIndex = -1
            old.forEach(v => v.destroy())
        }
        const n = entries ? entries.length : 0
        if (n === 0) return []
        const selected = Math.max(0, Math.min(current || 0, n - 1))
        const created = []
        for (let i = 0; i < n; ++i) {
            const e = entries[i]
            const isEntry = e !== null && typeof e === "object" && ("url" in e)
            const props = {}
            if (isEntry) {
                if (e.title) props.title = e.title
                if (e.icon) props.icon = e.icon
                if (e.zoom > 0 && e.zoom !== 1) props.zoomFactor = e.zoom
                if (e.muted) props.audioMuted = true
                if (e.engine) props.engine = e.engine
            }
            if (options.lazy && i !== selected) props.discarded = true
            const view = _create(isEntry ? e.url : e, props)
            if (view) created.push(view)
        }
        const base = views.length
        views = views.concat(created)
        const at = base + Math.min(selected, created.length - 1)
        if (currentIndex === at) _updateVisibility()
        else currentIndex = at
        created.forEach((v, i) => tabOpened(v, base + i))
        sessionChanged()
        return created
    }

    function _create(url, properties) {
        const target = url === undefined || url === null || url === "" ? homeUrl : url
        const props = Object.assign({}, properties || {}, { url: target, visible: false })
        // DevTools frontends are Chromium views whatever the rules say.
        let engine = props.devToolsFor ? "chromium" : props.engine
        delete props.engine
        if (!engine && typeof engineFor === "function") engine = engineFor(target)
        if (!engine) engine = defaultEngine
        let delegate = _delegateFor(engine)
        if (!delegate) {
            console.warn("WebTabs: engine not available:", engine, "- using chromium")
            delegate = viewDelegate
        }
        const view = delegate.createObject(tabs, props)
        if (!view) {
            console.warn("WebTabs: could not create view:", delegate.errorString())
            return null
        }
        view.anchors.fill = tabs
        _wire(view)
        return view
    }

    function _delegateFor(engine) {
        if (!engine || engine === "chromium") return viewDelegate
        if (viewDelegates && viewDelegates[engine]) return viewDelegates[engine]
        if (engine in _builtinDelegates) return _builtinDelegates[engine]
        const m = _builtinEngines[engine]
        let delegate = null
        if (m) {
            try {
                delegate = Qt.createQmlObject("import QtQuick; import " + m[0] + "; Component { "
                                              + m[1] + " {} }", tabs, "WebTabs-" + engine)
            } catch (e) {
                // The module is not installed (e.g. built without -Dservo).
            }
        }
        _builtinDelegates[engine] = delegate
        return delegate
    }
    function _engineList() {
        const names = ["chromium"]
        for (const n of Object.keys(_builtinEngines).concat(Object.keys(viewDelegates || {})))
            if (names.indexOf(n) < 0 && _delegateFor(n)) names.push(n)
        return names
    }

    function _updateVisibility() {
        for (let i = 0; i < views.length; ++i) {
            const v = views[i]
            v.visible = i === currentIndex
            if (v.visible && v.discarded) v.discarded = false
        }
    }

    function _wire(view) {
        _attachedStore = userScriptStore
        if (userScriptStore) userScriptStore.attach(view)
        _attachedHistory = historyStore
        if (historyStore) historyStore.attach(view)
        view.urlChanged.connect(tabs.sessionChanged)
        view.titleChanged.connect(tabs.sessionChanged)
        view.iconChanged.connect(tabs.sessionChanged)
        view.zoomFactorChanged.connect(tabs.sessionChanged)
        view.audioMutedChanged.connect(tabs.sessionChanged)
        view.discardedChanged.connect(tabs.sessionChanged)
        view.navigationRequested.connect(url => { if (tabs.siteSettings) tabs.siteSettings.apply(url) })
        view.loadStarted.connect(url => tabs._restoreZoom(view, url))
        view.zoomFactorChanged.connect(() => tabs._storeZoom(view))
        _restoreZoom(view, view.url)
        view.newWindowRequested.connect((url, userGesture, background) => {
            if (tabs.openPopupsInNewTabs)
                tabs.openTab(url, background, tabs.indexOf(view) + 1)
            else
                view.url = url
        })
        view.closeRequested.connect(() => { if (tabs.closeOnRequest) tabs.closeTab(tabs.indexOf(view)) })
        view.contextMenuRequested.connect((x, y, link, sel, editable) =>
            tabs.contextMenuRequested(view, x, y, link, sel, editable))
        // Request signals are only connected while intercepted, so that CEF's
        // defaults apply otherwise (the view checks for connected handlers).
        // Engines without them ("requests" feature) are left alone.
        if (!view.supports("requests")) return
        const forward = (enabled, signal, handler) => {
            const update = () => {
                if (tabs[enabled] && !handler.connected) { signal.connect(handler.fn); handler.connected = true }
                else if (!tabs[enabled] && handler.connected) { signal.disconnect(handler.fn); handler.connected = false }
            }
            tabs[enabled + "Changed"].connect(update)
            update()
        }
        forward("interceptJavaScriptDialogs", view.javaScriptDialogRequested,
                { fn: d => tabs.javaScriptDialogRequested(view, d) })
        // Permission requests are also handled while siteSettings is set
        // (remembered decisions).
        const permissions = { connected: false, fn: r => tabs._answerPermission(view, r) }
        const updatePermissions = () => {
            const on = tabs.interceptPermissions || !!tabs.siteSettings
            try {
                if (on && !permissions.connected) view.permissionRequested.connect(permissions.fn)
                else if (!on && permissions.connected) view.permissionRequested.disconnect(permissions.fn)
                permissions.connected = on
            } catch (e) {  // the tab is gone
                tabs.interceptPermissionsChanged.disconnect(updatePermissions)
                tabs.siteSettingsChanged.disconnect(updatePermissions)
            }
        }
        tabs.interceptPermissionsChanged.connect(updatePermissions)
        tabs.siteSettingsChanged.connect(updatePermissions)
        updatePermissions()
        forward("interceptFileDialogs", view.fileDialogRequested,
                { fn: r => tabs.fileDialogRequested(view, r) })
        forward("interceptDownloads", view.downloadRequested,
                { fn: d => tabs.downloadRequested(view, d) })
    }
}
