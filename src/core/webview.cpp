#include "webview.h"

#include <QJSEngine>
#include <QMetaObject>

WebView::WebView(QQuickItem* parent) : QQuickItem(parent) {}

WebView::~WebView() = default;

bool WebView::supports(const QString& feature) const {
  return features().contains(feature);
}

void WebView::setTitle(const QString& title) {
  if (title == m_title)
    return;
  m_title = title;
  Q_EMIT titleChanged();
}

void WebView::setIcon(const QUrl& icon) {
  if (icon == m_icon)
    return;
  m_icon = icon;
  Q_EMIT iconChanged();
}

void WebView::setAudioMuted(bool) {
  // No "audio" feature: stays unmuted.
}

void WebView::setActive(bool active) {
  if (active == m_active)
    return;
  m_active = active;
  Q_EMIT activeChanged();
}

void WebView::setDiscarded(bool) {
  // No "discard" feature: the view stays live.
}

void WebView::loadHtml(const QString& html) {
  setUrl(QUrl(QStringLiteral("data:text/html;charset=utf-8,") +
              QString::fromLatin1(QUrl::toPercentEncoding(html))));
}

void WebView::runJavaScript(const QString& script) {
  evaluateJavaScript(script);
}

void WebView::find(const QString&, bool, bool) {
  Q_EMIT findResult(0, 0, true);
}

void WebView::stopFinding(bool) {}

void WebView::updateLoading(bool loading) {
  if (loading == m_loading)
    return;
  m_loading = loading;
  Q_EMIT loadingChanged();
}

void WebView::updateLoadProgress(double progress) {
  if (qFuzzyCompare(progress, m_loadProgress))
    return;
  m_loadProgress = progress;
  Q_EMIT loadProgressChanged();
}

void WebView::updateNavigationState(bool canGoBack, bool canGoForward) {
  if (canGoBack == m_canGoBack && canGoForward == m_canGoForward)
    return;
  m_canGoBack = canGoBack;
  m_canGoForward = canGoForward;
  Q_EMIT navigationStateChanged();
}

void WebView::updateHoveredUrl(const QString& url) {
  if (url == m_hoveredUrl)
    return;
  m_hoveredUrl = url;
  Q_EMIT hoveredUrlChanged();
}

void WebView::updateReady(bool ready) {
  if (ready == m_ready)
    return;
  m_ready = ready;
  Q_EMIT readyChanged();
}

void WebView::reportFramePath(const QString& path) {
  if (path == m_framePathReported)
    return;
  m_framePathReported = path;
  QMetaObject::invokeMethod(
      this,
      [this, path] {
        if (path == m_framePath)
          return;
        m_framePath = path;
        Q_EMIT framePathChanged();
      },
      Qt::QueuedConnection);
}

QJSValue WebView::toJSValue(QJSEngine* engine, const QVariant& value) {
  if (!value.isValid())
    return QJSValue(QJSValue::UndefinedValue);
  switch (value.typeId()) {
    case QMetaType::QVariantMap: {
      const QVariantMap map = value.toMap();
      QJSValue obj = engine->newObject();
      for (auto it = map.cbegin(); it != map.cend(); ++it)
        obj.setProperty(it.key(), toJSValue(engine, it.value()));
      return obj;
    }
    case QMetaType::QVariantHash: {
      const QVariantHash hash = value.toHash();
      QJSValue obj = engine->newObject();
      for (auto it = hash.cbegin(); it != hash.cend(); ++it)
        obj.setProperty(it.key(), toJSValue(engine, it.value()));
      return obj;
    }
    case QMetaType::QVariantList:
    case QMetaType::QStringList: {
      const QVariantList list = value.toList();
      QJSValue arr = engine->newArray(uint(list.size()));
      for (qsizetype i = 0; i < list.size(); ++i)
        arr.setProperty(quint32(i), toJSValue(engine, list.at(i)));
      return arr;
    }
    default:
      return engine->toScriptValue(value);
  }
}
