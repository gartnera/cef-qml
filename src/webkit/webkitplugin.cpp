#include "webkitplugin.h"

#include <QDir>
#include <QFileInfo>
#include <QtQml>

#include <dlfcn.h>

#include "wpewebview.h"

namespace {

#ifdef WEBKIT_QML_BUNDLE
// Release tarballs bundle WPE WebKit (-Dwebkit_bundle) at WEBKIT_QML_BUNDLE,
// relative to this plugin. The library comes through the plugin's RUNPATH;
// its processes and injected bundle are found through these variables
// (WebKit is patched to honour WEBKIT_EXEC_PATH in release builds, see
// scripts/wpewebkit/). Variables set by the user win.
void useBundledWebKit() {
  Dl_info info;
  if (!dladdr(reinterpret_cast<void*>(&useBundledWebKit), &info) || !info.dli_fname)
    return;
  const QDir bundle(QFileInfo(QString::fromLocal8Bit(info.dli_fname)).absoluteDir().filePath(
      QStringLiteral(WEBKIT_QML_BUNDLE)));
  const QString exec = bundle.filePath(QStringLiteral("libexec/wpe-webkit-2.0"));
  const QString injected = bundle.filePath(QStringLiteral("lib/wpe-webkit-2.0/injected-bundle"));
  if (!QFileInfo::exists(exec))
    return;
  if (!qEnvironmentVariableIsSet("WEBKIT_EXEC_PATH"))
    qputenv("WEBKIT_EXEC_PATH", QDir::cleanPath(exec).toLocal8Bit());
  if (!qEnvironmentVariableIsSet("WEBKIT_INJECTED_BUNDLE_PATH"))
    qputenv("WEBKIT_INJECTED_BUNDLE_PATH", QDir::cleanPath(injected).toLocal8Bit());
}
#endif

}  // namespace

void WebKitQmlPlugin::registerTypes(const char* uri) {
#ifdef WEBKIT_QML_BUNDLE
  useBundledWebKit();
#endif
  // Also registered by CefQml and ServoQml; any import gives QML the base type.
  qmlRegisterUncreatableType<WebView>(
      uri, 1, 0, "WebView",
      QStringLiteral("WebView is the base type of CefWebView, ServoWebView and WebKitWebView"));
  qmlRegisterType<WpeWebView>(uri, 1, 0, "WebKitWebView");
}
