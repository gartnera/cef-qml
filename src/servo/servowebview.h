#pragma once

#include <QImage>
#include <QRegion>
#include <QJSValue>
#include <QPointer>
#include <QQuickItem>
#include <QUrl>

#include <atomic>
#include <optional>

#include "servo_qml.h"
#include "webview.h"

class ServoWebView;

// Process-wide Servo instance. Servo is started by the first ServoWebView,
// in its own process (servo-qml-host) unless SERVO_QML_IN_PROCESS=1 (see
// servoapi.h); its event loop is spun on the GUI thread whenever it asks
// for it (the wake callback), and it shuts down when the application quits.
// If the Servo process dies, the next view starts a new one.
class ServoEngine : public QObject {
  Q_OBJECT

 public:
  // Starts Servo on first use. nullptr once shut down, or when Servo
  // failed to start.
  static ServoEngine* instance();
  // The engine if it is running; never starts it.
  static ServoEngine* running();

  void attach(ServoWebView* view);
  void detach(ServoWebView* view);
  void spinSoon();

 private:
  ServoEngine() = default;
  bool start();
  void spin();
  void shutdown();
  static void wake(void* user);

  QList<ServoWebView*> m_views;
  std::atomic<bool> m_spinPending{false};
  bool m_shutDown = false;
  bool m_hooksInstalled = false;
};

// A web view backed by Servo (https://servo.org), rendered off-screen into
// the Qt Quick scene. A WebView: QML typed against WebView (the browser
// frame in CefQml.Components) works with it as with CefWebView. Optional
// WebView features it does not have yet (find, edit commands, history list,
// security, decision requests, ...) are no-ops; `features` lists what it
// has.
class ServoWebView : public WebView {
  Q_OBJECT
  // Where Servo runs: "process" (servo-qml-host, the default) or
  // "in-process" (SERVO_QML_IN_PROCESS=1).
  Q_PROPERTY(QString processMode READ processMode CONSTANT)

 public:
  explicit ServoWebView(QQuickItem* parent = nullptr);
  ~ServoWebView() override;

  QString engine() const override { return QStringLiteral("servo"); }
  QStringList features() const override;

  void setUrl(const QUrl& url) override;
  void setZoomFactor(double zoom) override;
  void setActive(bool active) override;
  // Frees the Servo view (and its frame); `url`, `title` and `zoomFactor`
  // stay. Setting it back to false, or reload(), loads `url` again.
  void setDiscarded(bool discarded) override;

  void goBack() override;
  void goForward() override;
  void reload() override;
  // The result is converted to JSON-like values; DOM nodes become
  // descriptive strings.
  void evaluateJavaScript(const QString& script, const QJSValue& callback = QJSValue()) override;
  void sendMouseClick(qreal x, qreal y, int button = Qt::LeftButton, int modifiers = 0,
                      int clickCount = 1) override;
  void sendMouseMove(qreal x, qreal y, int modifiers = 0) override;
  void sendMouseWheel(qreal x, qreal y, int deltaX, int deltaY, int modifiers = 0,
                      bool pixels = false) override;
  void sendKey(int key, int modifiers = 0, const QString& text = QString()) override;

  QString processMode() const;
  // Makes the Servo process abort, to test crash handling. Does nothing
  // unless SERVO_QML_ALLOW_TEST_CRASH=1 is set (and in process mode).
  Q_INVOKABLE void crashEngineForTesting();

  // Called by ServoEngine when Servo shuts down.
  void releaseServoView();

 Q_SIGNALS:
  // WebView's signals, as Servo emits them: loadProgress is 0.1 when a load
  // starts, 0.5 once <head> is parsed and 1 when complete; loadFinished's
  // httpStatusCode is 0 (Servo does not report it); consoleMessage has no
  // source or line; newWindowRequested reports target=_blank and
  // window.open (Servo is told no; if nothing is connected the URL opens
  // here); renderProcessTerminated (status 0) when Servo reports a crash
  // or its process dies (then the view is dropped: reload() or a new url
  // starts a new Servo process).
  // Same as renderProcessTerminated, with Servo's message.
  void crashed(const QString& reason);

 protected:
  void componentComplete() override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void itemChange(ItemChange change, const ItemChangeData& value) override;
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;

  void mousePressEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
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
  qreal dpr() const;
  void sendKeyEvent(bool down, int key, Qt::KeyboardModifiers mods, const QString& text,
                    bool repeat);
  void mouseButton(bool down, Qt::MouseButton button, QPointF pos);
  void mouseMove(QPointF pos);
  void wheel(QPointF pos, QPoint angle, QPoint pixels);
  void setLoadStatus(int status);
  void load(const QUrl& url);

  static const ServoQmlViewCallbacks s_callbacks;
  static void onFrame(void* user, const uint8_t* rgba, uint32_t w, uint32_t h);
  static void onUrl(void* user, const char* url);
  static void onTitle(void* user, const char* title);
  static void onStatusText(void* user, const char* text);
  static void onLoadStatus(void* user, int status);
  static void onHistory(void* user, bool back, bool forward);
  static void onCursor(void* user, int cursor);
  static void onConsole(void* user, int level, const char* message);
  static void onNewWindow(void* user, const char* url);
  static void onCrashed(void* user, const char* reason);

  ServoQmlView* m_view = nullptr;
  bool m_released = false;  // Servo shut down under us
  bool m_crashed = false;   // the Servo process died with this view
  // Servo drops loads for a view it has not finished creating; until the
  // view reports its first URL, a new `url` waits here.
  bool m_viewStarted = false;
  bool m_loadPending = false;
  // Set once that waiting load is sent: the initial about:blank may still
  // report its title and load status; they are ignored until Servo reports
  // another URL.
  bool m_skipBlank = false;
  std::optional<QString> m_titleWhileSkipping;
  int m_statusWhileSkipping = -1;  // SERVO_QML_LOAD_*, -1: none
  QSize m_viewSize;  // device pixels last given to Servo
  qreal m_viewScale = 0;

  QImage m_frame;
  QRegion m_frameDamage;  // changed since the last upload
};
