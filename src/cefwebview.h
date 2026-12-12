#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QRegion>
#include <QSet>
#include <QJSValue>
#include <QJsonValue>
#include <QVariant>

#include <functional>
#include <memory>

#include "dmabufimporter.h"
#include <QQuickItem>
#include <QRect>
#include <QUrl>

#include "include/cef_base.h"

#include "requests.h"
#include "webview.h"

class CefQmlClient;
class CefBrowser;
class CefBrowserHost;

// A Chromium browser rendered off-screen (CEF OSR) into a Qt Quick texture.
//
//   import CefQml
//   CefWebView { anchors.fill: parent; url: "https://example.com" }
class CefWebView : public WebView {
  Q_OBJECT

  // Applied when the browser is created. Use "transparent" for see-through pages.
  Q_PROPERTY(QColor backgroundColor READ backgroundColor WRITE setBackgroundColor NOTIFY backgroundColorChanged)
  Q_PROPERTY(int frameRate READ frameRate WRITE setFrameRate NOTIFY frameRateChanged)
  // JavaScript sources run in every document before the page's own scripts
  // (Page.addScriptToEvaluateOnNewDocument).
  Q_PROPERTY(QStringList userScripts READ userScripts WRITE setUserScripts NOTIFY userScriptsChanged)
  // DevTools. Set devToolsFor to another CefWebView to make this view the
  // DevTools inspector of that view: it loads Chromium's bundled DevTools
  // frontend, connected in-process to the inspected browser's DevTools
  // protocol (no native window, no remote debugging port). A view is
  // inspected by at most one frontend: when another view is set to inspect
  // it, the previous frontend is released. A frontend emits closeRequested
  // when its DevTools go away by themselves: closeDevTools() on the inspected
  // view, another frontend taking over, or the inspected view's browser
  // closing (tab closed, discarded). Setting devToolsFor to null releases the
  // frontend's browser and leaves the view empty. While devToolsFor is set,
  // url is the frontend's (a devtools: URL); setting another one is ignored.
  Q_PROPERTY(CefWebView* devToolsFor READ devToolsFor WRITE setDevToolsFor NOTIFY devToolsForChanged)
  // On the inspected side: the view showing this view's DevTools, or null.
  Q_PROPERTY(CefWebView* devToolsView READ devToolsView NOTIFY devToolsChanged)
  Q_PROPERTY(bool hasDevTools READ hasDevTools NOTIFY devToolsChanged)
  // On the frontend side: true while the frontend is connected to the
  // inspected page.
  Q_PROPERTY(bool devToolsConnected READ devToolsConnected NOTIFY devToolsConnectedChanged)


 public:
  explicit CefWebView(QQuickItem* parent = nullptr);
  ~CefWebView() override;

  QString engine() const override { return QStringLiteral("chromium"); }
  QStringList features() const override;

  void setUrl(const QUrl& url) override;
  void setDiscarded(bool discarded) override;
  void setZoomFactor(double factor) override;
  void setAudioMuted(bool muted) override;
  void setActive(bool active) override;
  QStringList userScripts() const { return m_userScripts; }
  void setUserScripts(const QStringList& scripts);
  QColor backgroundColor() const { return m_backgroundColor; }
  void setBackgroundColor(const QColor& color);
  int frameRate() const { return m_frameRate; }
  void setFrameRate(int fps);
  CefWebView* devToolsFor() const { return m_devToolsFor; }
  void setDevToolsFor(CefWebView* view);
  CefWebView* devToolsView() const { return m_devToolsView; }
  bool hasDevTools() const { return m_devToolsView != nullptr; }
  bool devToolsConnected() const { return m_devToolsConnected; }

  // WebView. navigationHistory() entries also carry displayUrl,
  // httpStatusCode and time (Date or undefined); empty while there is no
  // browser. evaluateJavaScript awaits promises; the result must be
  // JSON-serializable.
  void goBack() override;
  void goForward() override;
  QVariantList navigationHistory() const override;
  bool goToHistoryEntry(int index) override;
  void reload() override;
  void reloadIgnoringCache() override;
  void stop() override;
  void runJavaScript(const QString& script) override;
  void evaluateJavaScript(const QString& script, const QJSValue& callback = QJSValue()) override;
  void loadHtml(const QString& html) override;
  void find(const QString& text, bool forward = true, bool matchCase = false) override;
  void stopFinding(bool clearSelection = true) override;
  void copy() override;
  void cut() override;
  void paste() override;
  void selectAll() override;
  void undo() override;
  void redo() override;
  // sendMouseClick moves the pointer there, gives the view the keyboard
  // focus (as a click does) and presses and releases `button` `clickCount`
  // times.
  void sendMouseClick(qreal x, qreal y, int button = Qt::LeftButton, int modifiers = 0,
                      int clickCount = 1) override;
  void sendMouseMove(qreal x, qreal y, int modifiers = 0) override;
  void sendMouseWheel(qreal x, qreal y, int deltaX, int deltaY, int modifiers = 0,
                      bool pixels = false) override;
  void sendKey(int key, int modifiers = 0, const QString& text = QString()) override;

  // Calls any Chrome DevTools Protocol method, e.g.
  //   devToolsMethod("Page.captureScreenshot", {format: "png"}, (r, err) => ...)
  // Calls made before the browser exists are queued. Returns the message id.
  Q_INVOKABLE int devToolsMethod(const QString& method,
                                 const QVariantMap& params = QVariantMap(),
                                 const QJSValue& callback = QJSValue());
  // Closes this view's DevTools (see devToolsView): the frontend view is
  // released and emits closeRequested. The page is not affected; breakpoints,
  // highlights and other DevTools state are dropped with the session.
  Q_INVOKABLE void closeDevTools();
  // Reveals the element at (x, y) (item coordinates) in the Elements panel
  // of this view's DevTools. DevTools must be open, or opened right after:
  // the element is revealed once the frontend has connected.
  Q_INVOKABLE void inspectElementAt(qreal x, qreal y);

 Q_SIGNALS:
  void backgroundColorChanged();
  void frameRateChanged();
  void userScriptsChanged();
  void devToolsForChanged();
  void devToolsChanged();
  void devToolsConnectedChanged();
  // DevTools protocol events. Enable a domain first, e.g.
  // devToolsMethod("Network.enable").
  void devToolsEvent(const QString& method, const QVariant& params);

  // WebView's signals, as Chromium emits them: navigationRequested comes
  // synchronously before a main-frame navigation sends its request (also
  // for each redirect, and for browser-initiated loads), so a handler can
  // prepare per-site state, e.g. Cef.setContentSetting() for the target; not
  // for same-document navigations. loadStarted: a new document committed.
  // No load signals are emitted for the internal about:blank bootstrap page.
  // If nothing is connected to newWindowRequested, the URL opens here.

  // Decision requests. Connect a handler and answer the request object
  // (accept()/reject(), grant()/deny()). Unhandled: JavaScript dialogs are
  // dismissed, permissions denied, file dialogs canceled, and downloads saved
  // to the user's download directory.
  void javaScriptDialogRequested(CefJavaScriptDialog* dialog);
  void permissionRequested(CefPermissionRequest* request);
  void fileDialogRequested(CefFileDialogRequest* request);
  void downloadRequested(CefDownload* download);


 protected:
  void componentComplete() override;
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;

  void mousePressEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseUngrabEvent() override;
  void hoverEnterEvent(QHoverEvent* event) override;
  void hoverMoveEvent(QHoverEvent* event) override;
  void hoverLeaveEvent(QHoverEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void keyReleaseEvent(QKeyEvent* event) override;
  void inputMethodEvent(QInputMethodEvent* event) override;
  QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;

 private:
  friend class CefQmlClient;

  void createBrowser();
  void releaseBrowser();
  CefRefPtr<CefBrowserHost> host() const;
  void forwardMouseButton(QMouseEvent* event, bool up, int clickCount);
  void setEditableFocused(bool focused);
  void applyZoom();
  void updateSecurity();
  QPoint toBrowser(QPointF pos) const;
  qreal devicePixelRatio() const;
  void loadInBrowser(const QUrl& url);
  bool isBootstrapLoad(const QUrl& url) const;
  // DevTools bridge, see "DevTools" in the .cpp.
  void detachFromDevToolsTarget();
  void setDevToolsView(CefWebView* view);
  void dropDevTools();
  void devToolsFrontendLost();
  void setDevToolsConnected(bool connected);
  void devToolsBindingCalled(const QString& payload);
  void devToolsConnect();
  void devToolsDisconnect();
  void devToolsFromFrontend(const QByteArray& message);
  void devToolsDeliverInspect();
  void devToolsQueueToFrontend(const QByteArray& message);
  void devToolsFlushToFrontend();
  void runFrontendScript(const QString& script);
  bool cefAllowNavigation(const QUrl& url) const;
  // Called by CefQmlClient for protocol messages of child sessions.
  void cefDevToolsSessionMessage(const QString& sessionId, const QByteArray& message);
  void resetInitialHistory();

  // Called by CefQmlClient (always on the GUI thread).
  void cefAfterCreated();
  void cefBeforeClose();
  QRect cefViewRect() const;
  // `dirty`: the changed part of `buffer` (pixels), relative to the last
  // frame of the same size.
  void cefPaint(bool popup, const void* buffer, int width, int height,
                const QRegion& dirty);
  // GPU frame (CEF_QML_ACCELERATED_PAINT), copied before returning.
  void cefAcceleratedPaint(bool popup, const DmabufImporter::Frame& frame);
  void cefPopupShow(bool show);
  void cefPopupSize(const QRect& rect);
  void cefAddressChange(const QUrl& url);
  void cefLoadStart(const QUrl& url);
  void cefLoadEnd(const QUrl& url, int httpStatusCode);
  void cefBeforeBrowse(const QUrl& url, bool userGesture, bool isRedirect);
  void cefLoadError(int errorCode, const QString& errorText, const QUrl& failedUrl);
  void cefTitleChange(const QString& title);
  void cefIconChange(const QUrl& icon);
  void cefLoadingStateChange(bool loading, bool canGoBack, bool canGoForward);
  void cefLoadProgress(double progress);
  void cefStatusMessage(const QString& message);
  void cefTooltip(const QString& text);
  void cefCursor(int cefCursorType);
  void cefFullscreen(bool fullscreen);
  void cefTextInputMode(bool editable);
  void cefImeBounds(const QRect& bounds);
  void cefDevToolsResult(int id, bool success, const QByteArray& json);
  void cefDevToolsEvent(const QString& method, const QByteArray& json);

  using DevToolsCallback = std::function<void(bool ok, const QJsonValue& result)>;
  int sendDevTools(const QString& method, const QVariantMap& params, DevToolsCallback cb);
  void flushDevToolsQueue();
  void applyUserScripts();
  void callJs(const QJSValue& callback, const QVariant& result, const QString& error);
  void pasteFromSystemClipboard();
  // True if the message was internal (clipboard bridge) and is consumed.
  bool cefConsoleMessage(const QString& message);

  CefRefPtr<CefQmlClient> m_client;

  struct PendingDevTools {
    int id;
    QByteArray message;
  };
  int m_nextDevToolsId = 1;
  QList<PendingDevTools> m_devToolsQueue;
  QHash<int, DevToolsCallback> m_devToolsCallbacks;
  QStringList m_userScripts;
  QStringList m_userScriptIds;
  QUrl m_deferredStartUrl;
  QUrl m_pendingLoad;
  bool m_internalScriptsInstalled = false;
  bool m_dropInitialHistoryEntry = false;
  bool m_bootstrapping = false;
  bool m_historyResetInFlight = false;

  // State shared with other engines (url, title, loading, ...) is in WebView.
  QString m_pendingHtml;
  QColor m_backgroundColor = Qt::white;
  int m_frameRate = 60;
  bool m_imeEnabled = false;  // Chromium's text input mode (IME)
  QRect m_imeBounds;

  // DevTools frontend side.
  QPointer<CefWebView> m_devToolsFor;
  QMetaObject::Connection m_devToolsTargetReady;
  QMetaObject::Connection m_devToolsTargetDestroyed;
  QString m_devToolsToken;          // the frontend document's connection
  bool m_devToolsConnectPending = false;
  bool m_devToolsConnected = false;
  QList<QByteArray> m_devToolsOutbox;
  bool m_devToolsFlushScheduled = false;
  // Inspected side.
  QPointer<CefWebView> m_devToolsView;
  QString m_devToolsSession;        // the frontend's root session
  QSet<QString> m_devToolsSessions; // it and its child sessions
  int m_devToolsGeneration = 0;
  int m_devToolsOverlayEnableId = -1;
  bool m_devToolsOverlayReady = false;
  int m_inspectNode = 0;            // backendNodeId waiting for the frontend

  QImage m_view;
  QImage m_popup;
  bool m_popupVisible = false;
  QRect m_popupRect;          // clamped to the view, DIP
  QRect m_popupOriginalRect;  // as requested by Chromium, DIP
  // Changed since updatePaintNode() last uploaded (an empty region: none).
  QRegion m_viewDamage;
  // GPU frames (CEF_QML_ACCELERATED_PAINT); null on the OnPaint path.
  std::unique_ptr<DmabufImporter> m_gpuView;
  std::unique_ptr<DmabufImporter> m_gpuPopup;
  QRegion m_popupDamage;
  bool m_viewOpaque = true;
  int m_clickCount = 1;
  QString m_lastFind;
};
