// Frame-path benchmark: how fast frames get from an engine to the screen.
//
//   qml6 scripts/bench-frames.qml -- --engine=chromium --scene=full --seconds=10
//
// Prints the engine's frames per second (WebView.frameCount), the window's
// rendered frames per second, and WebView.framePath ("image", "gl-texture"
// or "external"). Run it under `time` (CPU of the whole process tree) or
// watch it in top to compare CPU cost, e.g. with and without
// CEF_QML_ACCELERATED_PAINT=1 or CEFQML_FRAME_UPLOAD=image.
//
// --engine   chromium (default), servo (needs -Dservo=enabled) or webkit
//            (needs -Dwebkit=enabled)
// --scene    full: the whole page changes every frame (worst case);
//            small: a 64 px box moves (typical: cursor, spinner);
//            or any URL
// --seconds  measuring time after a 2 s warm-up (default 10)
// --size     window size, WxH (default 1280x800)
import QtQuick
import QtQuick.Window

Window {
    id: win
    visible: true
    title: "bench-frames"

    function arg(name, fallback) {
        const v = Qt.application.arguments.find(a => a.startsWith("--" + name + "="))
        return v ? v.substring(name.length + 3) : fallback
    }

    readonly property string engine: arg("engine", "chromium")
    readonly property string scene: arg("scene", "full")
    readonly property int seconds: parseInt(arg("seconds", "10"))
    readonly property var size: arg("size", "1280x800").split("x").map(Number)
    width: size[0]
    height: size[1]

    readonly property string fullScene: "data:text/html," + encodeURIComponent(`
<style>html,body{margin:0;height:100%}
body{background:linear-gradient(90deg,#f00,#0f0,#00f,#f00);background-size:400% 100%;
animation:a 2s linear infinite}@keyframes a{to{background-position:400% 0}}</style>`)
    readonly property string smallScene: "data:text/html," + encodeURIComponent(`
<style>body{margin:0;background:#fff}
div{position:absolute;top:100px;left:0;width:64px;height:64px;background:#08f;
animation:m 2s ease-in-out infinite alternate}@keyframes m{to{left:calc(100% - 64px)}}</style><div></div>`)

    property var view: null
    property int windowFrames: 0
    property int startViewFrames: 0
    property int startWindowFrames: 0
    property double startTime: 0

    Connections {
        target: win
        function onFrameSwapped() { win.windowFrames++ }
    }

    Component.onCompleted: {
        const types = { chromium: ["CefQml", "CefWebView"], servo: ["ServoQml", "ServoWebView"],
                        webkit: ["WebKitQml", "WebKitWebView"] }
        const t = types[engine]
        if (!t) {
            console.error("unknown engine", engine)
            Qt.exit(2)
            return
        }
        view = Qt.createQmlObject(`import QtQuick; import ${t[0]}; ${t[1]} { anchors.fill: parent }`,
                                  win.contentItem, "bench")
        view.url = scene === "full" ? fullScene : scene === "small" ? smallScene : scene
        warmup.start()
    }

    Timer {
        id: warmup
        interval: 2000
        onTriggered: {
            win.startViewFrames = win.view.frameCount
            win.startWindowFrames = win.windowFrames
            win.startTime = Date.now()
            measure.start()
        }
    }

    Timer {
        id: measure
        interval: win.seconds * 1000
        onTriggered: {
            const s = (Date.now() - win.startTime) / 1000
            const viewFps = (win.view.frameCount - win.startViewFrames) / s
            const windowFps = (win.windowFrames - win.startWindowFrames) / s
            console.log(`engine=${win.engine} scene=${win.scene} size=${win.width}x${win.height}`
                        + ` framePath=${win.view.framePath || "-"}`
                        + ` engineFps=${viewFps.toFixed(1)} windowFps=${windowFps.toFixed(1)}`)
            Qt.exit(0)
        }
    }
}
