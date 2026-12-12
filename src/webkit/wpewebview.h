#pragma once

#include <QImage>
#include <QPointer>
#include <QRegion>
#include <QTimer>

#include <glib.h>

#include "webview.h"

typedef struct _WebKitWebView WebKitWebView;
typedef struct _WebKitUserContentManager WebKitUserContentManager;
typedef struct _WPEBuffer WPEBuffer;
typedef struct _WPERectangle WPERectangle;
typedef struct _WPEView WPEView;

// A web view backed by WPE WebKit (https://wpewebkit.org), through its
// WPEPlatform API: the page renders off-screen into shared-memory buffers
// (wpeplatform.h) that are shown in the Qt Quick scene with FrameNode, and
// Qt input events are translated into WPE events. A WebView: QML typed
// against WebView (the browser frame in CefQml.Components) works with it as
// with CefWebView and ServoWebView.
//
// WebKit runs its web content in separate processes (WebKitWebProcess,
// WebKitNetworkProcess); this item lives in the UI process, driven by the
// GLib main loop that Qt's event dispatcher runs on Linux.
class WpeWebView : public WebView {
  Q_OBJECT

 public:
  explicit WpeWebView(QQuickItem* parent = nullptr);
  ~WpeWebView() override;

  QString engine() const override { return QStringLiteral("webkit"); }
  QStringList features() const override;

  void setUrl(const QUrl& url) override;
  void setZoomFactor(double zoom) override;
  void setAudioMuted(bool muted) override;
  void setActive(bool active) override;
  // Drops the WebKit view (its web process goes away when no other view
  // uses it); url, title and zoomFactor stay.
  void setDiscarded(bool discarded) override;

  void goBack() override;
  void goForward() override;
  void reload() override;
  void reloadIgnoringCache() override;
  void stop() override;
  QVariantList navigationHistory() const override;
  bool goToHistoryEntry(int index) override;

  // Promises are awaited; the result is converted to JSON-like values.
  void evaluateJavaScript(const QString& script, const QJSValue& callback = QJSValue()) override;

  // findResult's activeMatch follows find() calls (WebKit does not report
  // which match is selected).
  void find(const QString& text, bool forward = true, bool matchCase = false) override;
  void stopFinding(bool clearSelection = true) override;

  void copy() override;
  void cut() override;
  void paste() override;
  void selectAll() override;
  void undo() override;
  void redo() override;

  void sendMouseClick(qreal x, qreal y, int button = Qt::LeftButton, int modifiers = 0,
                      int clickCount = 1) override;
  void sendMouseMove(qreal x, qreal y, int modifiers = 0) override;
  void sendMouseWheel(qreal x, qreal y, int deltaX, int deltaY, int modifiers = 0,
                      bool pixels = false) override;
  void sendKey(int key, int modifiers = 0, const QString& text = QString()) override;

  // Ends the page's web process (renderProcessTerminated, reason 2);
  // reload() starts a new one.
  Q_INVOKABLE void terminateWebProcess();

  // From the WPEPlatform view (wpeplatform.cpp).
  bool wpeRenderBuffer(WPEBuffer* buffer, const WPERectangle* damage, unsigned nDamage,
                       GError** error);
  void wpeSetCursor(const char* name);

 Q_SIGNALS:
  // WebView's signals, as WebKit emits them: consoleMessage comes from a
  // script in the page's world (console.* and uncaught errors; source and
  // line only for errors); newWindowRequested for target=_blank and
  // window.open (WebKit is told no; if nothing is connected the URL opens
  // here); renderProcessTerminated with WebKit's
  // WebKitWebProcessTerminationReason (0 crashed, 1 memory limit, 2 by the
  // API) -- reload() starts a new web process.

 protected:
  void componentComplete() override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
  void releaseResources() override;

  void mousePressEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
  void hoverEnterEvent(QHoverEvent* e) override;
  void hoverMoveEvent(QHoverEvent* e) override;
  void hoverLeaveEvent(QHoverEvent* e) override;
  void wheelEvent(QWheelEvent* e) override;
  void keyPressEvent(QKeyEvent* e) override;
  void keyReleaseEvent(QKeyEvent* e) override;
  void focusInEvent(QFocusEvent* e) override;
  void focusOutEvent(QFocusEvent* e) override;

 private:
  void ensureView();
  void freeView();
  void syncSize();
  void syncVisibility();
  qreal dpr() const;
  void load(const QUrl& url);
  void connectWindow(QQuickWindow* window);
  // Tells WebKit the shown frame is on screen (paces its rendering).
  void frameDone();

  void pointerButton(bool down, Qt::MouseButton button, QPointF pos, Qt::KeyboardModifiers mods,
                     unsigned time, int pressCount);
  void pointerMove(QPointF pos, Qt::KeyboardModifiers mods, unsigned time, int type = 0);
  void key(bool down, int qtKey, Qt::KeyboardModifiers mods, const QString& text,
           unsigned keyval, unsigned keycode, unsigned time);
  void updateSecurity();
  void editingCommand(const char* command);

  // WebKitWebView signal handlers.
  static void onLoadChanged(WebKitWebView*, int event, gpointer self);
  static gboolean onLoadFailed(WebKitWebView*, int event, const char* uri, GError* error,
                               gpointer self);
  static void onUriChanged(WebKitWebView*, gpointer, gpointer self);
  static void onTitleChanged(WebKitWebView*, gpointer, gpointer self);
  static void onProgressChanged(WebKitWebView*, gpointer, gpointer self);
  static void onHistoryChanged(gpointer list, gpointer, gpointer, gpointer self);
  static void onMouseTargetChanged(WebKitWebView*, gpointer hitTest, unsigned, gpointer self);
  static gpointer onCreate(WebKitWebView*, gpointer navigationAction, gpointer self);
  static void onClose(WebKitWebView*, gpointer self);
  static void onTerminated(WebKitWebView*, int reason, gpointer self);
  static gboolean onContextMenu(WebKitWebView*, gpointer menu, gpointer hitTest, gpointer self);
  static gboolean onEnterFullscreen(WebKitWebView*, gpointer self);
  static gboolean onLeaveFullscreen(WebKitWebView*, gpointer self);
  static void onInsecureContent(WebKitWebView*, int, gpointer self);
  static void onScriptMessage(WebKitUserContentManager*, gpointer value, gpointer self);
  static void onFoundText(gpointer controller, unsigned count, gpointer self);
  static void onFailedToFindText(gpointer controller, gpointer self);
  static void onCountedMatches(gpointer controller, unsigned count, gpointer self);

  WebKitWebView* m_webView = nullptr;
  WPEView* m_wpeView = nullptr;  // owned by m_webView
  QSize m_viewSize;   // logical size last given to WebKit
  qreal m_viewScale = 0;
  bool m_loadPending = false;  // `url` set before the view existed
  bool m_mixedContent = false;
  bool m_terminated = false;  // the web process ended; reload() loads m_url
  Qt::MouseButtons m_buttons;

  // The last frame, copied out of WebKit's buffer, and what changed in it
  // since the last upload.
  QImage m_frame;
  qreal m_frameScale = 1;
  QRegion m_frameDamage;
  // WebKit's buffer for the frame being shown: reported rendered (and
  // released) once Qt has presented it, or after kFrameTimeoutMs if Qt
  // does not render (hidden window, no window).
  WPEBuffer* m_pendingBuffer = nullptr;
  QTimer m_frameTimeout;
  QPointer<QQuickWindow> m_window;
  QMetaObject::Connection m_swapConnection;

  QString m_findText;
  bool m_findMatchCase = false;
  int m_findCount = 0;
  int m_findActive = 0;
};
