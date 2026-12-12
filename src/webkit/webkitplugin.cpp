#include "webkitplugin.h"

#include <QtQml>

#include "wpewebview.h"

void WebKitQmlPlugin::registerTypes(const char* uri) {
  // Also registered by CefQml and ServoQml; any import gives QML the base type.
  qmlRegisterUncreatableType<WebView>(
      uri, 1, 0, "WebView",
      QStringLiteral("WebView is the base type of CefWebView, ServoWebView and WebKitWebView"));
  qmlRegisterType<WpeWebView>(uri, 1, 0, "WebKitWebView");
}
