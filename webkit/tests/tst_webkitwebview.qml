import QtQuick
import QtTest
import WebKitQml

// WebKitWebView (WebKitQml module, -Dwebkit=enabled). Run by the "webkit-*"
// meson tests: tests/run.sh with TEST_INPUT pointing here.
Item {
    id: root
    width: 800; height: 600

    WebKitWebView {
        id: view
        anchors.fill: parent
        focus: true
    }

    SignalSpy { id: newWindowSpy; target: view; signalName: "newWindowRequested" }
    SignalSpy { id: consoleSpy; target: view; signalName: "consoleMessage" }
    SignalSpy { id: loadSpy; target: view; signalName: "loadFinished" }
    SignalSpy { id: findSpy; target: view; signalName: "findResult" }
    SignalSpy { id: menuSpy; target: view; signalName: "contextMenuRequested" }
    SignalSpy { id: terminatedSpy; target: view; signalName: "renderProcessTerminated" }

    // The engine-neutral base type (also registered by WebKitQml).
    property WebView base: view
    // Scene graph API, to know which FrameNode path to expect.
    readonly property int graphicsApi: GraphicsInfo.api

    TestCase {
        name: "WebKitWebView"
        when: windowShown

        // Loads `html` and waits until the page has loaded and painted.
        function load(html) {
            const frames = view.frameCount
            loadSpy.clear()
            view.loadHtml(html)
            tryVerify(() => loadSpy.count > 0, 30000, "load finished")
            tryVerify(() => view.frameCount > frames, 10000, "painted")
        }

        // Synchronous evaluateJavaScript.
        function js(script) {
            let done = false, result, error
            view.evaluateJavaScript(script, (r, e) => { result = r; error = e; done = true })
            tryVerify(() => done, 10000, "evaluated: " + script)
            if (error !== undefined)
                fail("JavaScript error: " + error)
            return result
        }

        function test_00_webview_base() {
            verify(root.base === view)
            compare(root.base.engine, "webkit")
            verify(root.base.supports("find"))
            verify(root.base.supports("history"))
            verify(!root.base.supports("devtools"))
            compare(root.base.discarded, false)
        }

        function test_01_load() {
            tryCompare(view, "ready", true, 20000)
            load("<title>First</title><body style='margin:0;background:#00ff00'>"
                 + "<script>console.log('hello', 6 * 7); console.warn({a: 1})</script>")
            compare(view.title, "First")
            verify(view.url.toString().startsWith("data:text/html"))
            compare(view.loadProgress, 1)
            compare(view.loading, false)
            tryVerify(() => consoleSpy.signalArguments.some(a => a[1] === "hello 42"
                                                                && a[0] === WebView.Info), 5000)
            tryVerify(() => consoleSpy.signalArguments.some(a => a[1] === '{"a":1}'
                                                                && a[0] === WebView.Warning), 5000)
            tryVerify(() => Qt.colorEqual(grabImage(view).pixel(400, 300), "#00ff00"), 10000,
                      "page painted")
        }

        function test_02_javascript() {
            compare(js("1 + 2"), 3)
            compare(js("'a' + 'b'"), "ab")
            compare(js("null"), null)
            compare(js("undefined"), undefined)
            compare(js("[1, 'x', false]"), [1, "x", false])
            compare(js("({n: 1, nested: {s: 'v'}})"), {n: 1, nested: {s: "v"}})
            compare(js("document.title"), "First")
            // Promises are awaited.
            compare(js("new Promise(r => setTimeout(() => r(7), 10))"), 7)

            let done = false, result, error
            view.evaluateJavaScript("throw new Error('boom')", (r, e) => { result = r; error = e; done = true })
            tryVerify(() => done, 10000)
            compare(result, undefined)
            verify(String(error).includes("boom"), "error reported: " + error)
        }

        function test_03_click() {
            load("<title>click</title><body style='margin:0'>"
                 + "<button id=b style='position:absolute;left:100px;top:100px;width:200px;height:100px'"
                 + " onclick=\"document.title = 'clicked ' + event.button + ' ' + event.detail\">Click</button>")
            view.sendMouseClick(200, 150)
            tryCompare(view, "title", "clicked 0 1", 10000)
        }

        function test_04_typing() {
            load("<title>typing</title><body style='margin:0'>"
                 + "<input id=i style='position:absolute;left:0;top:0;width:400px;height:50px'"
                 + " onkeydown=\"if (event.key === 'Enter') document.title = 'enter:' + this.value + ':' + event.code\">")
            view.sendMouseClick(100, 25)
            tryVerify(() => js("document.activeElement.id") === "i", 10000, "input focused")
            tryCompare(view, "editableFocused", true, 5000)
            view.sendKey(Qt.Key_H, Qt.ShiftModifier, "H")
            view.sendKey(Qt.Key_I, 0, "i")
            view.sendKey(Qt.Key_Space, 0, " ")
            view.sendKey(Qt.Key_1, 0, "1")
            view.sendKey(Qt.Key_Backspace)
            view.sendKey(Qt.Key_Exclam, Qt.ShiftModifier, "!")
            view.sendKey(Qt.Key_Return)
            tryCompare(view, "title", "enter:Hi !:Enter", 10000)
            js("document.activeElement.blur()")
            tryCompare(view, "editableFocused", false, 5000)
        }

        function test_05_wheel() {
            load("<title>scroll</title><body style='margin:0'><div style='height:5000px'></div>")
            compare(js("window.scrollY"), 0)
            // Qt convention: a negative angle delta scrolls down.
            view.sendMouseWheel(400, 300, 0, -360)
            tryVerify(() => js("window.scrollY") > 0, 10000, "scrolled down")
            const down = js("window.scrollY")
            view.sendMouseWheel(400, 300, 0, 120)
            tryVerify(() => js("window.scrollY") < down, 10000, "scrolled back up")
        }

        function test_06_hover() {
            load("<title>hover</title><body style='margin:0'>"
                 + "<a href='https://example.org/hovered' style='display:block;width:300px;height:100px'>link</a>")
            view.sendMouseMove(50, 50)
            tryVerify(() => view.hoveredUrl.indexOf("example.org/hovered") >= 0, 10000,
                      "hoveredUrl: " + view.hoveredUrl)
            view.sendMouseMove(600, 500)
            tryCompare(view, "hoveredUrl", "", 10000)
        }

        function test_07_new_window() {
            load("<title>popup</title><body style='margin:0'>"
                 + "<a target=_blank href='https://example.org/popup' style='display:block;width:300px;height:100px'>open</a>")
            newWindowSpy.clear()
            view.sendMouseClick(50, 50)
            tryCompare(newWindowSpy, "count", 1, 10000)
            compare(newWindowSpy.signalArguments[0][0], "https://example.org/popup")
            compare(newWindowSpy.signalArguments[0][1], true, "user gesture")
            // The page did not navigate.
            compare(view.title, "popup")
        }

        function test_08_history() {
            load("<title>A</title>")
            load("<title>B</title>")
            tryCompare(view, "canGoBack", true, 10000)
            compare(view.canGoForward, false)
            let h = view.navigationHistory()
            verify(h.length >= 2)
            compare(h[h.length - 1].title, "B")
            verify(h[h.length - 1].current)
            compare(h[h.length - 2].title, "A")
            view.goBack()
            tryCompare(view, "title", "A", 10000)
            tryCompare(view, "canGoForward", true, 10000)
            h = view.navigationHistory()
            compare(h[h.length - 1].title, "B")
            verify(!h[h.length - 1].current)
            verify(h[h.length - 2].current)
            verify(view.goToHistoryEntry(h.length - 1))
            tryCompare(view, "title", "B", 10000)
        }

        function test_09_zoom() {
            load("<title>zoom</title>")
            compare(js("window.innerWidth"), 800)
            view.zoomFactor = 2
            tryVerify(() => js("window.innerWidth") === 400, 10000, "zoomed")
            view.zoomFactor = 1
            tryVerify(() => js("window.innerWidth") === 800, 10000, "unzoomed")
        }

        function test_10_resize() {
            view.anchors.fill = undefined
            view.width = 500
            view.height = 400
            tryVerify(() => js("window.innerWidth") === 500, 10000, "resized")
            compare(js("window.innerHeight"), 400)
            view.anchors.fill = root
            tryVerify(() => js("window.innerWidth") === 800, 10000, "restored")
        }

        // Only damaged rects are copied and uploaded: a change to one box
        // must show, the rest of the frame must stay.
        function test_11_partial_paint() {
            const px = (x, y) => grabImage(view).pixel(x, y).toString()
            load(`<title>boxes</title><body style="margin:0;background:rgb(0,0,255)">
                <div id="a" style="position:absolute;left:0;top:0;width:100px;height:50px;background:rgb(255,0,0)"></div>
                <div id="b" style="position:absolute;left:0;top:300px;width:100px;height:50px;background:rgb(0,255,0)"></div>`)
            tryVerify(() => Qt.colorEqual(grabImage(view).pixel(50, 325), "#00ff00"), 10000, "box b painted")
            js("document.getElementById('a').style.background = 'rgb(255,255,0)'")
            tryVerify(() => Qt.colorEqual(grabImage(view).pixel(50, 25), "#ffff00"), 10000, "box a repainted")
            compare(px(50, 325), Qt.color("#00ff00").toString(), "box b kept")
            compare(px(400, 200), Qt.color("#0000ff").toString(), "background kept")
            js("document.getElementById('b').style.background = 'rgb(255,0,255)'")
            tryVerify(() => Qt.colorEqual(grabImage(view).pixel(50, 325), "#ff00ff"), 10000, "box b repainted")
            compare(px(50, 25), Qt.color("#ffff00").toString(), "box a kept")
            compare(view.framePath, root.graphicsApi === GraphicsInfo.OpenGL ? "gl-texture" : "image")
        }

        function test_12_find() {
            load("<title>find</title><body>apple banana apple cherry APPLE</body>")
            findSpy.clear()
            view.find("apple")
            tryVerify(() => findSpy.count > 0, 10000)
            compare(findSpy.signalArguments[findSpy.count - 1][0], 3)
            compare(findSpy.signalArguments[findSpy.count - 1][1], 1)
            findSpy.clear()
            view.find("apple", true, true)
            tryVerify(() => findSpy.count > 0, 10000)
            compare(findSpy.signalArguments[findSpy.count - 1][0], 2, "match case")
            findSpy.clear()
            view.find("durian")
            tryVerify(() => findSpy.count > 0, 10000)
            compare(findSpy.signalArguments[findSpy.count - 1][0], 0)
            view.stopFinding()
        }

        function test_13_edit() {
            load("<title>edit</title><body style='margin:0'>"
                 + "<input id=i value='hello' style='position:absolute;left:0;top:0;width:400px;height:50px'>")
            view.sendMouseClick(100, 25)
            tryVerify(() => js("document.activeElement.id") === "i", 10000, "input focused")
            view.selectAll()
            tryVerify(() => js("document.activeElement.selectionEnd - document.activeElement.selectionStart") === 5,
                      5000, "selected")
            view.cut()
            tryVerify(() => js("document.getElementById('i').value") === "", 5000, "cut")
            view.undo()
            tryVerify(() => js("document.getElementById('i').value") === "hello", 5000, "undone")
        }

        function test_14_context_menu() {
            load("<title>menu</title><body style='margin:0'>"
                 + "<a href='https://example.org/menu' style='display:block;width:300px;height:100px'>link</a>")
            menuSpy.clear()
            view.sendMouseClick(50, 50, Qt.RightButton)
            tryCompare(menuSpy, "count", 1, 10000)
            const a = menuSpy.signalArguments[0]
            verify(Math.abs(a[0] - 50) <= 1 && Math.abs(a[1] - 50) <= 1, "position " + a[0] + "," + a[1])
            compare(a[2], "https://example.org/menu")
            compare(a[4], false)
        }

        function test_15_discard() {
            load("<title>keep</title><body style='background:#00ff00'>")
            const url = view.url
            view.discarded = true
            compare(view.ready, false)
            compare(view.title, "keep")
            compare(view.url, url)
            loadSpy.clear()
            view.discarded = false
            tryCompare(view, "ready", true, 10000)
            tryVerify(() => loadSpy.count > 0, 30000, "loaded again")
            compare(js("document.title"), "keep")
        }

        function test_16_audio_muted() {
            compare(view.audioMuted, false)
            view.audioMuted = true
            compare(view.audioMuted, true)
            view.audioMuted = false
            compare(view.audioMuted, false)
        }

        // The web process ending (crash, or terminateWebProcess()) is
        // reported, and reload() brings the page back in a new one.
        function test_99_web_process_terminated() {
            load("<title>before</title><body style='margin:0;background:rgb(0,0,255)'>")
            terminatedSpy.clear()
            view.terminateWebProcess()
            tryVerify(() => terminatedSpy.count > 0, 10000, "renderProcessTerminated")
            compare(terminatedSpy.signalArguments[0][0], 2)
            loadSpy.clear()
            // The view keeps its page's URL and title.
            verify(view.url.toString().startsWith("data:"))
            compare(view.title, "before")
            view.reload()
            tryVerify(() => loadSpy.count > 0, 30000, "loaded again")
            compare(js("document.title"), "before")
            tryVerify(() => Qt.colorEqual(grabImage(view).pixel(400, 300), "#0000ff"), 10000,
                      "painted again")
        }
    }
}
