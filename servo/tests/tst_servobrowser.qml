// Servo tabs in the reference Browser (CefQml.Components): engine choice,
// moving a tab between engines, sessions, closed tabs, discarding, and
// Chromium-only features turning themselves off. Run by the servo-* meson
// tests (TEST_INPUT=servo/tests).
import QtQuick
import QtTest
import CefQml
import CefQml.Components
import ServoQml

Item {
    id: root
    width: 1000
    height: 700

    function page(title, color) {
        return "data:text/html," + encodeURIComponent("<title>" + title + "</title><body style='margin:0;background:"
                                                      + (color || "#00ff00") + "'>")
    }

    Browser {
        id: browser
        anchors.fill: parent
        focus: true
        sessionStore: null
        historyStore: null
    }

    SignalSpy { id: replacedSpy; target: browser.tabs; signalName: "tabReplaced" }

    TestCase {
        name: "ServoBrowser"
        when: windowShown

        function view() { return browser.currentView }
        function js(v, script) {
            let out = null
            v.evaluateJavaScript(script, (r, e) => out = [r, e])
            tryVerify(() => out !== null, 20000, script)
            return out[0]
        }
        function reset() {
            browser.tabs.engineFor = null
            browser.tabs.restore([page("start")], 0)
            tryCompare(browser, "title", "start", 20000)
        }

        function initTestCase() {
            tryCompare(browser.tabs, "count", 1, 20000)
        }

        function test_01_available() {
            const engines = browser.tabs.availableEngines
            compare(engines[0], "chromium")
            verify(engines.indexOf("servo") >= 0, JSON.stringify(engines))
            verify(browser.tabs.engineAvailable("servo"))
            verify(!browser.tabs.engineAvailable("no-such-engine"))
        }

        function test_02_open_servo_tab() {
            reset()
            const v = browser.controller.openTab(page("servo tab"), { engine: "servo" })
            verify(v)
            compare(v.engine, "servo")
            verify(v instanceof ServoWebView)
            compare(browser.currentView, v)
            tryCompare(browser, "title", "servo tab", 30000)
            tryVerify(() => v.frameCount > 0, 20000, "painted")
            compare(js(v, "1 + 1"), 2)
            // The badge shows the non-default engine.
            const badge = findChild(browser, "engineBadge")
            verify(badge && badge.visible)
            compare(badge.text, "Servo")
            // Chromium-only actions are off for it.
            verify(!browser.actions.action("devtools.toggle").enabled)
            verify(browser.actions.action("engine.chromium").enabled)
            verify(!browser.actions.action("engine.servo").enabled)
            compare(browser.devToolsPanel ? browser.devToolsPanel.show(v) : null, null)
        }

        function test_03_switch_engine() {
            reset()
            const old = view()
            compare(old.engine, "chromium")
            old.zoomFactor = 1.25
            replacedSpy.clear()
            browser.trigger("engine.servo")
            compare(replacedSpy.count, 1)
            const v = view()
            compare(v.engine, "servo")
            compare(browser.tabs.count, 1)
            compare(v.zoomFactor, 1.25)
            tryCompare(v, "title", "start", 30000)
            browser.trigger("engine.chromium")
            compare(view().engine, "chromium")
            tryCompare(browser, "title", "start", 20000)
            compare(view().zoomFactor, 1.25)
            view().zoomFactor = 1
        }

        function test_04_engine_rules() {
            reset()
            browser.tabs.engineFor = url => url.toString().indexOf("servo-rule") >= 0 ? "servo" : ""
            const a = browser.controller.openTab(page("servo-rule"))
            compare(a.engine, "servo")
            const b = browser.controller.openTab(page("other"))
            compare(b.engine, "chromium")
            // An explicit engine wins over the rule.
            const c = browser.controller.openTab(page("servo-rule 2"), { engine: "chromium" })
            compare(c.engine, "chromium")
            // An unknown engine falls back to Chromium.
            ignoreWarning(/engine not available: nope/)
            const d = browser.controller.openTab(page("x"), { engine: "nope" })
            compare(d.engine, "chromium")
            browser.tabs.engineFor = null
        }

        function test_05_session_and_closed_tabs() {
            reset()
            browser.controller.openTab(page("s1"), { engine: "servo" })
            tryCompare(browser, "title", "s1", 30000)
            const ss = sessionComponent.createObject(root, { tabs: browser.tabs, controller: browser.controller })
            const snap = ss.snapshot()
            compare(snap.tabs.length, 2)
            verify(!("engine" in snap.tabs[0]))
            compare(snap.tabs[1].engine, "servo")

            // Restore: the engine comes back, lazily discarded in the background.
            const views = browser.tabs.restore(snap.tabs, 0, { lazy: true })
            compare(views[1].engine, "servo")
            verify(views[1].discarded)
            verify(!views[1].ready)
            browser.tabs.currentIndex = 1
            tryCompare(views[1], "discarded", false, 5000)
            tryCompare(views[1], "title", "s1", 30000)
            tryVerify(() => views[1].ready && views[1].frameCount > 0, 30000)

            // Closed tabs remember the engine.
            browser.controller.closeTab(1)
            const closed = browser.controller.closedTabs
            compare(closed[closed.length - 1].engine, "servo")
            const reopened = browser.controller.reopenClosedTab()
            compare(reopened.engine, "servo")
            tryCompare(reopened, "title", "s1", 30000)
            ss.destroy()
        }

        function test_06_discard() {
            reset()
            const v = browser.controller.openTab(page("discard me"), { engine: "servo" })
            tryCompare(v, "title", "discard me", 30000)
            browser.tabs.currentIndex = 0
            verify(browser.tabs.discard(1))
            verify(v.discarded)
            verify(!v.ready)
            compare(v.title, "discard me")
            browser.tabs.currentIndex = 1
            tryCompare(v, "discarded", false, 5000)
            tryVerify(() => v.ready, 20000)
            // The page itself loaded again (not just the kept title).
            tryVerify(() => js(v, "document.title") === "discard me", 30000)
        }

        function test_07_page_tools_without_cdp() {
            reset()
            const html = "<title>tools</title><body style='margin:0'>"
                       + "<a href='#a' style='display:block;width:200px;height:40px'>one</a>"
                       + "<a href='#b' style='display:block;width:200px;height:40px'>two</a>"
            const v = browser.controller.openTab("data:text/html," + encodeURIComponent(html),
                                                 { engine: "servo" })
            tryCompare(v, "title", "tools", 30000)
            tryVerify(() => !v.loading && v.frameCount > 0, 30000)
            // Link hints run their page library through evaluateJavaScript
            // when there is no DevTools protocol.
            shownSpy.clear()
            browser.linkHints.show("open")
            tryCompare(shownSpy, "count", 1, 20000)
            compare(shownSpy.signalArguments[0][0], 2)
            verify(browser.linkHints.active)
            browser.linkHints.cancel()
            // No userscripts host on a Servo tab.
            verify(!browser.userScriptStore.attach(v))
        }

        function test_08_history() {
            const origin = root.httpOrigin
            if (!origin) skip("needs TEST_HTTP_ORIGIN (tests/run.sh with python3)")
            reset()
            const v = browser.controller.openTab("about:blank", { engine: "servo" })
            history.attach(v)
            verify(history.isAttached(v))
            const url = origin + "/p1?html=" + encodeURIComponent("<title>servo visit</title>")
            v.url = url
            for (let i = 0; i < 300 && !history.contains(url); ++i) wait(100)
            if (!history.contains(url))
                fail("page: " + js(v, "location.href + ' | ' + document.readyState + ' | ' + document.title")
                     + " view: " + v.url + " loading " + v.loading)
            tryCompare(history.entry(url), "title", "servo visit", 10000)
            history.detach(v)
        }
    }

    readonly property string httpOrigin: Cef.environment("TEST_HTTP_ORIGIN")

    HistoryStore { id: history; path: ""; saveDelay: 0 }

    SignalSpy { id: shownSpy; target: browser.linkHints; signalName: "shown" }

    Component {
        id: sessionComponent
        SessionStore { name: "" }
    }
}
