// Loaded by the cef-qml launcher (meson test 'launcher', verify-release.sh):
// passes when the launcher starts, finds CefQml on its import path and
// exits with 0.
import QtQuick
import CefQml

Item {
    Component.onCompleted: {
        console.log("launcher: CefQml", typeof Cef.environment === "function" ? "ok" : "missing")
        Qt.callLater(Qt.quit)
    }
}
