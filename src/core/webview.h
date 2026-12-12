#pragma once

#include <QJSValue>
#include <QQuickItem>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

#include "coreglobal.h"

// The engine-neutral web view: what a browser frame (CefQml.Components)
// needs from any engine. CefWebView (Chromium) and ServoWebView (Servo)
// derive from it, so QML typed against WebView works with either:
//
//   property WebView view
//   Text { text: view.title }
//   Button { enabled: view.canGoBack; onClicked: view.goBack() }
//
// Engine-specific API (DevTools, userscripts, decision requests, ...) stays
// on the subclass. `engine` names the engine and `features` lists the
// optional parts of this interface it implements; supports(name) checks one.
// Unsupported invokables are harmless no-ops (find() reports no matches,
// navigationHistory() is empty, ...).
//
// Lives in libcefqmlcore.so, shared by every engine's QML plugin, so that
// there is exactly one WebView meta-object in the process.
class CEFQML_CORE_EXPORT WebView : public QQuickItem {
  Q_OBJECT

  Q_PROPERTY(QString engine READ engine CONSTANT)
  // Optional features this view implements: "find", "edit" (copy(), paste()
  // and the other edit commands), "history" (navigationHistory(),
  // goToHistoryEntry()), "stop", "audio" (audioMuted), "discard",
  // "security" (secure, certificate), "editableFocus" (editableFocused),
  // "contextMenu" (contextMenuRequested), "icon" (the page's favicon),
  // "tooltip", "fullscreen", plus engine-specific ones (CefWebView: "devtools",
  // "userScripts", "requests", "cdp").
  Q_PROPERTY(QStringList features READ features CONSTANT)

  Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged)
  // The page's title and favicon. Writable as placeholders (e.g. for a
  // restored or discarded tab); the page's own values replace them.
  Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY titleChanged)
  Q_PROPERTY(QUrl icon READ icon WRITE setIcon NOTIFY iconChanged)
  Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
  Q_PROPERTY(double loadProgress READ loadProgress NOTIFY loadProgressChanged)
  Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY navigationStateChanged)
  Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY navigationStateChanged)
  // Link under the pointer ("" when none).
  Q_PROPERTY(QString hoveredUrl READ hoveredUrl NOTIFY hoveredUrlChanged)
  Q_PROPERTY(QString tooltip READ tooltip NOTIFY tooltipChanged)
  // Page zoom, 0.25 .. 5.
  Q_PROPERTY(double zoomFactor READ zoomFactor WRITE setZoomFactor NOTIFY zoomFactorChanged)
  Q_PROPERTY(bool audioMuted READ audioMuted WRITE setAudioMuted NOTIFY audioMutedChanged)
  Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY fullscreenChanged)
  // Set to false to keep the page alive but stop it from rendering.
  Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
  // True once the engine's view exists.
  Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
  // Frames received so far.
  Q_PROPERTY(int frameCount READ frameCount NOTIFY frameSwapped)
  // How frames reach the screen, for diagnostics: "image" (a new texture
  // from a CPU image per frame), "gl-texture" (CPU frame, dirty rows
  // uploaded into a persistent GL texture), "external" (a GPU buffer from
  // the engine, no CPU copy); "" before the first frame is shown.
  Q_PROPERTY(QString framePath READ framePath NOTIFY framePathChanged)
  // A discarded view has no engine view (no memory, no processes) but keeps
  // url, title, icon and zoomFactor; setting it back to false (or reload())
  // loads `url` again. Views without the "discard" feature stay false.
  Q_PROPERTY(bool discarded READ discarded WRITE setDiscarded NOTIFY discardedChanged)
  // The focused element of the page takes typed text.
  Q_PROPERTY(bool editableFocused READ editableFocused NOTIFY editableFocusedChanged)
  // https (or wss) with a valid certificate and no mixed content.
  Q_PROPERTY(bool secure READ secure NOTIFY securityChanged)
  // Certificate summary of the current page, {} for non-TLS pages (see
  // CefWebView for the keys).
  Q_PROPERTY(QVariantMap certificate READ certificate NOTIFY securityChanged)

 public:
  // Levels of consoleMessage(), the same for every engine.
  enum ConsoleLevel { Debug = 0, Info, Warning, Error };
  Q_ENUM(ConsoleLevel)

  explicit WebView(QQuickItem* parent = nullptr);
  ~WebView() override;

  virtual QString engine() const = 0;
  virtual QStringList features() const { return {}; }
  Q_INVOKABLE bool supports(const QString& feature) const;

  QUrl url() const { return m_url; }
  virtual void setUrl(const QUrl& url) = 0;
  QString title() const { return m_title; }
  virtual void setTitle(const QString& title);
  QUrl icon() const { return m_icon; }
  virtual void setIcon(const QUrl& icon);
  bool loading() const { return m_loading; }
  double loadProgress() const { return m_loadProgress; }
  bool canGoBack() const { return m_canGoBack; }
  bool canGoForward() const { return m_canGoForward; }
  QString hoveredUrl() const { return m_hoveredUrl; }
  QString tooltip() const { return m_tooltip; }
  double zoomFactor() const { return m_zoomFactor; }
  virtual void setZoomFactor(double factor) = 0;
  bool audioMuted() const { return m_audioMuted; }
  virtual void setAudioMuted(bool muted);
  bool fullscreen() const { return m_fullscreen; }
  bool active() const { return m_active; }
  virtual void setActive(bool active);
  bool ready() const { return m_ready; }
  int frameCount() const { return m_frameCount; }
  QString framePath() const { return m_framePath; }
  bool discarded() const { return m_discarded; }
  virtual void setDiscarded(bool discarded);
  bool editableFocused() const { return m_editableFocused; }
  bool secure() const { return m_secure; }
  QVariantMap certificate() const { return m_certificate; }

  // Navigation.
  Q_INVOKABLE virtual void goBack() = 0;
  Q_INVOKABLE virtual void goForward() = 0;
  Q_INVOKABLE virtual void reload() = 0;
  // Reloads bypassing the cache; engines without one reload.
  Q_INVOKABLE virtual void reloadIgnoringCache() { reload(); }
  Q_INVOKABLE virtual void stop() {}
  // The back/forward list, oldest first: [{url, title, current, ...}].
  Q_INVOKABLE virtual QVariantList navigationHistory() const { return {}; }
  Q_INVOKABLE virtual bool goToHistoryEntry(int) { return false; }
  // Loads an HTML string (as a data: URL).
  Q_INVOKABLE virtual void loadHtml(const QString& html);

  // Scripting. evaluateJavaScript calls `callback(result, error)` once;
  // the result is JSON-like, on failure it is undefined and `error` is a
  // message.
  Q_INVOKABLE virtual void runJavaScript(const QString& script);
  Q_INVOKABLE virtual void evaluateJavaScript(const QString& script,
                                              const QJSValue& callback = QJSValue()) = 0;

  // Find in page; results arrive through findResult. Without the "find"
  // feature, find() reports no matches.
  Q_INVOKABLE virtual void find(const QString& text, bool forward = true, bool matchCase = false);
  Q_INVOKABLE virtual void stopFinding(bool clearSelection = true);

  // Edit commands on the focused frame ("edit" feature).
  Q_INVOKABLE virtual void copy() {}
  Q_INVOKABLE virtual void cut() {}
  Q_INVOKABLE virtual void paste() {}
  Q_INVOKABLE virtual void selectAll() {}
  Q_INVOKABLE virtual void undo() {}
  Q_INVOKABLE virtual void redo() {}

  // Real (trusted) input events, as if the user did them; coordinates are
  // in item space, `modifiers` are Qt.KeyboardModifier flags.
  Q_INVOKABLE virtual void sendMouseClick(qreal x, qreal y, int button = Qt::LeftButton,
                                          int modifiers = 0, int clickCount = 1) = 0;
  Q_INVOKABLE virtual void sendMouseMove(qreal x, qreal y, int modifiers = 0) = 0;
  // Wheel deltas as QWheelEvent::angleDelta (120 per notch), or pixels
  // when `pixels` is true.
  Q_INVOKABLE virtual void sendMouseWheel(qreal x, qreal y, int deltaX, int deltaY,
                                          int modifiers = 0, bool pixels = false) = 0;
  // Presses and releases `key` (a Qt.Key). `text` defaults to the key's
  // character for printable keys without Ctrl/Alt/Meta.
  Q_INVOKABLE virtual void sendKey(int key, int modifiers = 0, const QString& text = QString()) = 0;

  // A JSON-like QVariant (maps, lists, scalars) as plain JavaScript values:
  // maps become objects and lists arrays at every depth (QJSEngine's own
  // conversion leaves nested lists as list wrappers on newer Qt, for which
  // Array.isArray() is false). An invalid QVariant is undefined.
  static QJSValue toJSValue(QJSEngine* engine, const QVariant& value);

 Q_SIGNALS:
  void urlChanged();
  void titleChanged();
  void iconChanged();
  void loadingChanged();
  void loadProgressChanged();
  void navigationStateChanged();
  void hoveredUrlChanged();
  void tooltipChanged();
  void zoomFactorChanged();
  void audioMutedChanged();
  void fullscreenChanged();
  void activeChanged();
  void readyChanged();
  void frameSwapped();
  void framePathChanged();
  void discardedChanged();
  void editableFocusedChanged();
  void securityChanged();

  // A page asked for a new window/tab (target=_blank, window.open, middle
  // click, ...). If nothing is connected, the engine may open the URL in
  // this view.
  void newWindowRequested(const QUrl& url, bool userGesture, bool background);
  // Before a main-frame navigation sends its request (engines that can
  // report it).
  void navigationRequested(const QUrl& url, bool userGesture, bool isRedirect);
  // Main-frame load events. httpStatusCode is 0 when the engine does not
  // report it.
  void loadStarted(const QUrl& url);
  void loadFailed(int errorCode, const QString& errorText, const QUrl& failedUrl);
  void loadFinished(const QUrl& url, int httpStatusCode);
  // `level` is a ConsoleLevel; `source` and `line` may be empty / 0.
  void consoleMessage(int level, const QString& message, const QString& source, int line);
  // window.close() from the page.
  void closeRequested();
  // Right click ("contextMenu" feature). Coordinates are in item space.
  void contextMenuRequested(qreal x, qreal y, const QUrl& linkUrl,
                            const QString& selectedText, bool editable);
  // The page's content process (or engine) went away. `status` is
  // engine-specific; `reason` is a message when the engine has one.
  void renderProcessTerminated(int status, const QString& reason);
  // Result of find(). activeMatch is 1-based.
  void findResult(int count, int activeMatch, bool finalUpdate);

 protected:
  // State shared by every engine. Subclasses update it and emit the
  // matching signal (the setters below do both).
  void updateLoading(bool loading);
  void updateLoadProgress(double progress);
  void updateNavigationState(bool canGoBack, bool canGoForward);
  void updateHoveredUrl(const QString& url);
  void updateReady(bool ready);
  // From updatePaintNode() (render thread): records the node's path and
  // notifies on the GUI thread.
  void reportFramePath(const QString& path);

  QUrl m_url;
  QString m_title;
  QUrl m_icon;
  bool m_loading = false;
  double m_loadProgress = 0;
  bool m_canGoBack = false;
  bool m_canGoForward = false;
  QString m_hoveredUrl;
  QString m_tooltip;
  double m_zoomFactor = 1.0;
  bool m_audioMuted = false;
  bool m_fullscreen = false;
  bool m_active = true;
  bool m_ready = false;
  bool m_discarded = false;
  int m_frameCount = 0;
  QString m_framePath;
  QString m_framePathReported;  // render thread side of m_framePath
  bool m_editableFocused = false;
  bool m_secure = false;
  QVariantMap m_certificate;
};
