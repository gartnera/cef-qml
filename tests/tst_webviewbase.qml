// The engine-neutral WebView base type, through a CefWebView.
// (servo/tests/tst_servowebview.qml checks the same for ServoWebView.)
import QtQuick
import QtTest
import CefQml

Item {
    id: root
    width: 400
    height: 300

    CefWebView {
        id: cef
        anchors.fill: parent
        url: "data:text/html,<title>base</title><body style='margin:0;background:rgb(0,0,255)'>"
    }

    // Everything below only knows the view as a WebView.
    property WebView view: cef

    SignalSpy { id: loadSpy; target: root.view; signalName: "loadFinished" }
    SignalSpy { id: findSpy; target: root.view; signalName: "findResult" }

    TestCase {
        name: "WebViewBase"
        when: windowShown

        function test_01_type() {
            verify(root.view === cef)
            compare(root.view.engine, "chromium")
            verify(root.view.supports("devtools"))
            verify(root.view.supports("find"))
            verify(!root.view.supports("no-such-feature"))
            verify(root.view.features.indexOf("cdp") >= 0)
            compare(WebView.Error, 3)
            compare(CefWebView.Error, WebView.Error)
        }

        function test_02_not_creatable() {
            let failed = false
            try {
                Qt.createQmlObject("import CefQml; WebView {}", root)
            } catch (e) {
                failed = true
            }
            verify(failed, "WebView is abstract")
        }

        function test_03_state_and_navigation() {
            tryCompare(root.view, "title", "base", 20000)
            tryCompare(root.view, "loading", false, 20000)
            compare(root.view.loadProgress, 1)
            verify(root.view.ready)
            verify(root.view.frameCount > 0)
            verify(!root.view.canGoBack)

            loadSpy.clear()
            root.view.loadHtml("<title>second</title><p>needle needle</p>")
            tryCompare(root.view, "title", "second", 20000)
            tryVerify(() => loadSpy.count > 0, 20000)
            // loadFinished(url, httpStatusCode)
            compare(loadSpy.signalArguments[loadSpy.count - 1].length, 2)
            tryCompare(root.view, "canGoBack", true, 20000)

            findSpy.clear()
            root.view.find("needle")
            tryVerify(() => findSpy.signalArguments.some(a => a[2] && a[0] === 2), 20000)
            root.view.stopFinding()

            root.view.goBack()
            tryCompare(root.view, "title", "base", 20000)
            compare(root.view.navigationHistory().length, 2)
        }

        function test_04_javascript() {
            let result, error, done = false
            root.view.evaluateJavaScript("6 * 7", (r, e) => { result = r; error = e; done = true })
            tryVerify(() => done, 20000)
            compare(result, 42)
            verify(!error)
        }

        function test_05_writable_state() {
            root.view.zoomFactor = 1.5
            compare(root.view.zoomFactor, 1.5)
            root.view.zoomFactor = 1
            root.view.title = "placeholder"
            compare(root.view.title, "placeholder")
            root.view.active = false
            compare(root.view.active, false)
            root.view.active = true
        }
    }
}
