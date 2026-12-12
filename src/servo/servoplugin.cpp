#include "servoplugin.h"

#include <QtQml>

#include "servowebview.h"

void ServoQmlPlugin::registerTypes(const char* uri) {
  // Also registered by CefQml; either import gives QML the base type.
  qmlRegisterUncreatableType<WebView>(
      uri, 1, 0, "WebView",
      QStringLiteral("WebView is the base type of CefWebView and ServoWebView"));
  qmlRegisterType<ServoWebView>(uri, 1, 0, "ServoWebView");
}
