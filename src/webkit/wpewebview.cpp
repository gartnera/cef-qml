#include "wpewebview.h"

#include <QAbstractEventDispatcher>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QQuickWindow>

#include <wpe/webkit.h>

#include <cstring>
#include <memory>
#include <tuple>

#include "framenode.h"
#include "wpeplatform.h"

Q_LOGGING_CATEGORY(lcWpe, "cefqml.webkit")

namespace {

// A frame not presented by Qt within this time is reported rendered anyway,
// so WebKit keeps going while the item is hidden or has no window.
constexpr int kFrameTimeoutMs = 100;

// Wraps the page's console and reports uncaught errors and the focused
// element's editability through the "cefqml" script message handler. Runs
// in the page's world (it has to, to see the page's console calls).
constexpr char kPageScript[] = R"JS((function () {
  const h = window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.cefqml;
  if (!h) return;
  const post = (m) => { try { h.postMessage(m); } catch (e) {} };
  const str = (x) => {
    if (typeof x === 'string') return x;
    if (x instanceof Error) return String(x);
    try { const j = JSON.stringify(x); return j === undefined ? String(x) : j; } catch (e) { return String(x); }
  };
  const levels = { debug: 0, log: 1, info: 1, warn: 2, error: 3 };
  for (const name in levels) {
    const orig = console[name];
    console[name] = function (...args) {
      post({ t: 'console', level: levels[name], message: args.map(str).join(' ') });
      return orig.apply(this, args);
    };
  }
  window.addEventListener('error', (e) => post({
    t: 'console', level: 3, message: 'Uncaught ' + (e.error ? String(e.error) : e.message),
    source: e.filename || '', line: e.lineno || 0 }));
  window.addEventListener('unhandledrejection', (e) => post({
    t: 'console', level: 3, message: 'Uncaught (in promise) ' + str(e.reason) }));
  const textInputs = /^(text|search|url|tel|email|password|number|date|datetime-local|month|time|week|)$/i;
  let last = null;
  const editable = () => {
    const a = document.activeElement;
    const v = !!a && (a.isContentEditable || a.tagName === 'TEXTAREA' ||
      (a.tagName === 'INPUT' && textInputs.test(a.getAttribute('type') || '')));
    if (v !== last) { last = v; post({ t: 'editable', value: v }); }
  };
  document.addEventListener('focusin', editable, true);
  document.addEventListener('focusout', () => setTimeout(editable, 0), true);
  window.addEventListener('pagehide', () => { if (last) post({ t: 'editable', value: false }); });
})();)JS";

WpeWebView* self(gpointer p) {
  return static_cast<WpeWebView*>(p);
}

unsigned eventTime() {
  return unsigned(g_get_monotonic_time() / 1000);
}

WPEModifiers wpeModifiers(Qt::KeyboardModifiers m, Qt::MouseButtons buttons = {}) {
  unsigned r = 0;
  if (m & Qt::ControlModifier) r |= WPE_MODIFIER_KEYBOARD_CONTROL;
  if (m & Qt::ShiftModifier) r |= WPE_MODIFIER_KEYBOARD_SHIFT;
  if (m & Qt::AltModifier) r |= WPE_MODIFIER_KEYBOARD_ALT;
  if (m & Qt::MetaModifier) r |= WPE_MODIFIER_KEYBOARD_META;
  if (buttons & Qt::LeftButton) r |= WPE_MODIFIER_POINTER_BUTTON1;
  if (buttons & Qt::MiddleButton) r |= WPE_MODIFIER_POINTER_BUTTON2;
  if (buttons & Qt::RightButton) r |= WPE_MODIFIER_POINTER_BUTTON3;
  if (buttons & Qt::BackButton) r |= WPE_MODIFIER_POINTER_BUTTON4;
  if (buttons & Qt::ForwardButton) r |= WPE_MODIFIER_POINTER_BUTTON5;
  return WPEModifiers(r);
}

unsigned wpeButton(Qt::MouseButton b) {
  switch (b) {
    case Qt::LeftButton: return WPE_BUTTON_PRIMARY;
    case Qt::MiddleButton: return WPE_BUTTON_MIDDLE;
    case Qt::RightButton: return WPE_BUTTON_SECONDARY;
    case Qt::BackButton: return 8;     // X11/evdev button numbering
    case Qt::ForwardButton: return 9;
    default: return 0;
  }
}

// Non-printable keys: Qt key -> keysym.
struct NamedKey {
  int qt;
  unsigned keyval;
};
constexpr NamedKey kNamedKeys[] = {
    {Qt::Key_Return, WPE_KEY_Return},       {Qt::Key_Enter, WPE_KEY_KP_Enter},
    {Qt::Key_Backspace, WPE_KEY_BackSpace}, {Qt::Key_Tab, WPE_KEY_Tab},
    {Qt::Key_Backtab, WPE_KEY_ISO_Left_Tab}, {Qt::Key_Escape, WPE_KEY_Escape},
    {Qt::Key_Delete, WPE_KEY_Delete},       {Qt::Key_Insert, WPE_KEY_Insert},
    {Qt::Key_Home, WPE_KEY_Home},           {Qt::Key_End, WPE_KEY_End},
    {Qt::Key_PageUp, WPE_KEY_Page_Up},      {Qt::Key_PageDown, WPE_KEY_Page_Down},
    {Qt::Key_Left, WPE_KEY_Left},           {Qt::Key_Right, WPE_KEY_Right},
    {Qt::Key_Up, WPE_KEY_Up},               {Qt::Key_Down, WPE_KEY_Down},
    {Qt::Key_Shift, WPE_KEY_Shift_L},       {Qt::Key_Control, WPE_KEY_Control_L},
    {Qt::Key_Alt, WPE_KEY_Alt_L},           {Qt::Key_AltGr, WPE_KEY_ISO_Level3_Shift},
    {Qt::Key_Meta, WPE_KEY_Meta_L},         {Qt::Key_Super_L, WPE_KEY_Super_L},
    {Qt::Key_Super_R, WPE_KEY_Super_R},     {Qt::Key_CapsLock, WPE_KEY_Caps_Lock},
    {Qt::Key_NumLock, WPE_KEY_Num_Lock},    {Qt::Key_ScrollLock, WPE_KEY_Scroll_Lock},
    {Qt::Key_Menu, WPE_KEY_Menu},           {Qt::Key_Print, WPE_KEY_Print},
    {Qt::Key_Pause, WPE_KEY_Pause},         {Qt::Key_Space, WPE_KEY_space},
};

// The keysym for a Qt key (when the platform gives none).
unsigned keyvalFor(int key, Qt::KeyboardModifiers mods, const QString& text) {
  for (const NamedKey& k : kNamedKeys) {
    if (k.qt == key)
      return k.keyval;
  }
  if (key >= Qt::Key_F1 && key <= Qt::Key_F35)
    return WPE_KEY_F1 + unsigned(key - Qt::Key_F1);
  // Printable: the character, which with Ctrl/Alt Qt may not report as
  // text (Ctrl+A gives "\x01").
  if (!text.isEmpty() && text.at(0).isPrint())
    return wpe_unicode_to_keyval(text.toUcs4().value(0));
  if (key >= Qt::Key_Space && key <= Qt::Key_AsciiTilde) {
    QChar ch(key);
    ch = (mods & Qt::ShiftModifier) ? ch.toUpper() : ch.toLower();
    return wpe_unicode_to_keyval(ch.unicode());
  }
  if (key > 0 && key < 0x01000000)
    return wpe_unicode_to_keyval(char32_t(key));
  return WPE_KEY_VoidSymbol;
}

// The hardware keycode producing `keyval` in the display's keymap (XKB,
// US layout unless configured otherwise); WebKit derives the DOM `code`
// from it.
unsigned keycodeFor(unsigned keyval) {
  WPEKeymapEntry* entries = nullptr;
  guint n = 0;
  unsigned code = 0;
  if (wpe_keymap_get_entries_for_keyval(wpe_display_get_keymap(cefqmlWpeDisplay()), keyval,
                                        &entries, &n) &&
      n > 0)
    code = entries[0].keycode;
  g_free(entries);
  return code;
}

Qt::CursorShape cursorShape(const char* name) {
  static const QHash<QByteArray, Qt::CursorShape> kShapes{
      {"default", Qt::ArrowCursor},       {"none", Qt::BlankCursor},
      {"pointer", Qt::PointingHandCursor}, {"context-menu", Qt::ArrowCursor},
      {"help", Qt::WhatsThisCursor},      {"progress", Qt::BusyCursor},
      {"wait", Qt::WaitCursor},           {"cell", Qt::CrossCursor},
      {"crosshair", Qt::CrossCursor},     {"text", Qt::IBeamCursor},
      {"vertical-text", Qt::IBeamCursor}, {"alias", Qt::DragLinkCursor},
      {"copy", Qt::DragCopyCursor},       {"move", Qt::SizeAllCursor},
      {"no-drop", Qt::ForbiddenCursor},   {"not-allowed", Qt::ForbiddenCursor},
      {"grab", Qt::OpenHandCursor},       {"grabbing", Qt::ClosedHandCursor},
      {"e-resize", Qt::SizeHorCursor},    {"w-resize", Qt::SizeHorCursor},
      {"ew-resize", Qt::SizeHorCursor},   {"n-resize", Qt::SizeVerCursor},
      {"s-resize", Qt::SizeVerCursor},    {"ns-resize", Qt::SizeVerCursor},
      {"ne-resize", Qt::SizeBDiagCursor}, {"sw-resize", Qt::SizeBDiagCursor},
      {"nesw-resize", Qt::SizeBDiagCursor}, {"nw-resize", Qt::SizeFDiagCursor},
      {"se-resize", Qt::SizeFDiagCursor}, {"nwse-resize", Qt::SizeFDiagCursor},
      {"col-resize", Qt::SplitHCursor},   {"row-resize", Qt::SplitVCursor},
      {"all-scroll", Qt::SizeAllCursor},
  };
  return kShapes.value(QByteArray(name), Qt::ArrowCursor);
}

void callJs(QObject* owner, const QJSValue& callback, const QVariant& result,
            const QString& error) {
  if (!callback.isCallable())
    return;
  QJSEngine* engine = qjsEngine(owner);
  if (!engine)
    return;
  const QJSValue undefined(QJSValue::UndefinedValue);
  QJSValue fn = callback;
  const QJSValue ret = fn.call({WebView::toJSValue(engine, result),
                               error.isEmpty() ? undefined : QJSValue(error)});
  if (ret.isError())
    qCWarning(lcWpe) << "callback threw:" << ret.toString();
}

// A JSCValue as JSON-like Qt values: undefined -> invalid QVariant.
QVariant jscToVariant(JSCValue* value) {
  if (!value || jsc_value_is_undefined(value))
    return {};
  if (jsc_value_is_null(value))
    return QVariant::fromValue(nullptr);
  char* json = jsc_value_to_json(value, 0);
  if (!json)
    return jsc_value_is_function(value) ? QVariant() : QVariant(QString());
  // Wrapped in an array so that scalars parse too.
  const QByteArray doc = "[" + QByteArray(json) + "]";
  g_free(json);
  return QJsonDocument::fromJson(doc).array().at(0).toVariant();
}

// Qt runs the GLib main loop that WebKit uses when its event dispatcher is
// the GLib one (the default on Linux). Otherwise (QT_NO_GLIB=1), pump it.
void ensureGlibPump() {
  static bool done = false;
  if (done)
    return;
  done = true;
  auto* dispatcher = QAbstractEventDispatcher::instance();
  if (dispatcher && dispatcher->inherits("QEventDispatcherGlib"))
    return;
  qCInfo(lcWpe) << "Qt is not running the GLib main loop: pumping it with a timer";
  auto* timer = new QTimer(QCoreApplication::instance());
  QObject::connect(timer, &QTimer::timeout, [] {
    for (int i = 0; i < 64 && g_main_context_iteration(nullptr, FALSE); i++) {
    }
  });
  timer->start(4);
}

WebKitNetworkSession* networkSession() {
  // One session for every view: WEBKIT_QML_PROFILE_DIR, else WebKit's
  // default session (data under $XDG_DATA_HOME/<program name>).
  static WebKitNetworkSession* session = [] {
    const QString dir = qEnvironmentVariable("WEBKIT_QML_PROFILE_DIR");
    if (dir.isEmpty())
      return static_cast<WebKitNetworkSession*>(g_object_ref(webkit_network_session_get_default()));
    const QByteArray data = QDir(dir).absoluteFilePath(QStringLiteral("data")).toUtf8();
    const QByteArray cache = QDir(dir).absoluteFilePath(QStringLiteral("cache")).toUtf8();
    return webkit_network_session_new(data.constData(), cache.constData());
  }();
  return session;
}

}  // namespace

WpeWebView::WpeWebView(QQuickItem* parent) : WebView(parent) {
  setFlag(ItemHasContents);
  setFlag(ItemIsFocusScope);
  setFlag(ItemAcceptsInputMethod);
  setAcceptedMouseButtons(Qt::AllButtons);
  setAcceptHoverEvents(true);
  m_frameTimeout.setSingleShot(true);
  m_frameTimeout.setInterval(kFrameTimeoutMs);
  connect(&m_frameTimeout, &QTimer::timeout, this, &WpeWebView::frameDone);
}

WpeWebView::~WpeWebView() {
  freeView();
}

QStringList WpeWebView::features() const {
  return {QStringLiteral("find"),        QStringLiteral("edit"),
          QStringLiteral("history"),     QStringLiteral("stop"),
          QStringLiteral("audio"),       QStringLiteral("discard"),
          QStringLiteral("security"),    QStringLiteral("editableFocus"),
          QStringLiteral("contextMenu"), QStringLiteral("fullscreen")};
}

qreal WpeWebView::dpr() const {
  return window() ? window()->effectiveDevicePixelRatio() : 1.0;
}

void WpeWebView::componentComplete() {
  WebView::componentComplete();
  ensureView();
}

void WpeWebView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
  WebView::geometryChange(newGeometry, oldGeometry);
  if (m_webView)
    syncSize();
  else
    ensureView();
}

void WpeWebView::itemChange(ItemChange change, const ItemChangeData& value) {
  WebView::itemChange(change, value);
  switch (change) {
    case ItemSceneChange:
      connectWindow(value.window);
      [[fallthrough]];
    case ItemDevicePixelRatioHasChanged:
      if (m_webView)
        syncSize();
      else
        ensureView();
      break;
    case ItemVisibleHasChanged:
      syncVisibility();
      break;
    default:
      break;
  }
}

void WpeWebView::connectWindow(QQuickWindow* window) {
  if (window == m_window)
    return;
  disconnect(m_swapConnection);
  m_window = window;
  if (window) {
    // frameSwapped is emitted on the render thread (threaded render loop).
    m_swapConnection = connect(window, &QQuickWindow::frameSwapped, this,
                               &WpeWebView::frameDone, Qt::QueuedConnection);
  }
}

void WpeWebView::ensureView() {
  if (m_webView || m_discarded || !isComponentComplete() || !window())
    return;
  if (width() <= 0 || height() <= 0)
    return;
  ensureGlibPump();
  WPEDisplay* display = cefqmlWpeDisplay();

  WebKitSettings* settings = webkit_settings_new();
  webkit_settings_set_enable_developer_extras(settings, TRUE);
  webkit_settings_set_javascript_can_open_windows_automatically(settings, TRUE);
  WebKitUserContentManager* content = webkit_user_content_manager_new();
  m_webView = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "display", display,
                                           "settings", settings, "network-session",
                                           networkSession(), "user-content-manager", content,
                                           nullptr));
  g_object_unref(settings);

  webkit_user_content_manager_register_script_message_handler(content, "cefqml", nullptr);
  g_signal_connect(content, "script-message-received::cefqml", G_CALLBACK(onScriptMessage),
                   this);
  WebKitUserScript* script = webkit_user_script_new(
      kPageScript, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
      WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
  webkit_user_content_manager_add_script(content, script);
  webkit_user_script_unref(script);
  g_object_unref(content);  // the view holds it

  m_wpeView = webkit_web_view_get_wpe_view(m_webView);
  cefqmlWpeViewSetItem(CEFQML_WPE_VIEW(m_wpeView), this);

  g_signal_connect(m_webView, "load-changed", G_CALLBACK(onLoadChanged), this);
  g_signal_connect(m_webView, "load-failed", G_CALLBACK(onLoadFailed), this);
  g_signal_connect(m_webView, "notify::uri", G_CALLBACK(onUriChanged), this);
  g_signal_connect(m_webView, "notify::title", G_CALLBACK(onTitleChanged), this);
  g_signal_connect(m_webView, "notify::estimated-load-progress", G_CALLBACK(onProgressChanged),
                   this);
  g_signal_connect(webkit_web_view_get_back_forward_list(m_webView), "changed",
                   G_CALLBACK(onHistoryChanged), this);
  g_signal_connect(m_webView, "mouse-target-changed", G_CALLBACK(onMouseTargetChanged), this);
  g_signal_connect(m_webView, "create", G_CALLBACK(onCreate), this);
  g_signal_connect(m_webView, "close", G_CALLBACK(onClose), this);
  g_signal_connect(m_webView, "web-process-terminated", G_CALLBACK(onTerminated), this);
  g_signal_connect(m_webView, "context-menu", G_CALLBACK(onContextMenu), this);
  g_signal_connect(m_webView, "enter-fullscreen", G_CALLBACK(onEnterFullscreen), this);
  g_signal_connect(m_webView, "leave-fullscreen", G_CALLBACK(onLeaveFullscreen), this);
  g_signal_connect(m_webView, "insecure-content-detected", G_CALLBACK(onInsecureContent), this);
  WebKitFindController* finder = webkit_web_view_get_find_controller(m_webView);
  g_signal_connect(finder, "found-text", G_CALLBACK(onFoundText), this);
  g_signal_connect(finder, "failed-to-find-text", G_CALLBACK(onFailedToFindText), this);
  g_signal_connect(finder, "counted-matches", G_CALLBACK(onCountedMatches), this);

  m_viewSize = QSize();
  m_viewScale = 0;
  syncSize();
  syncVisibility();
  if (hasActiveFocus())
    wpe_view_focus_in(m_wpeView);
  webkit_web_view_set_is_muted(m_webView, m_audioMuted);
  if (!qFuzzyCompare(m_zoomFactor, 1.0))
    webkit_web_view_set_zoom_level(m_webView, m_zoomFactor);

  updateReady(true);
  const QUrl url = m_url;
  m_loadPending = false;
  if (url.isValid() && !url.isEmpty())
    load(url);
}

void WpeWebView::freeView() {
  if (!m_webView)
    return;
  frameDone();
  m_frameTimeout.stop();
  WebKitWebView* view = std::exchange(m_webView, nullptr);
  WPEView* wpeView = std::exchange(m_wpeView, nullptr);
  cefqmlWpeViewSetItem(CEFQML_WPE_VIEW(wpeView), nullptr);
  g_signal_handlers_disconnect_by_data(view, this);
  g_signal_handlers_disconnect_by_data(webkit_web_view_get_back_forward_list(view), this);
  g_signal_handlers_disconnect_by_data(webkit_web_view_get_find_controller(view), this);
  g_signal_handlers_disconnect_by_data(webkit_web_view_get_user_content_manager(view), this);
  g_object_unref(view);
  updateReady(false);
}

void WpeWebView::syncSize() {
  if (!m_webView)
    return;
  const QSize size(qMax(1, qRound(width())), qMax(1, qRound(height())));
  const qreal scale = dpr();
  WPEToplevel* toplevel = wpe_view_get_toplevel(m_wpeView);
  if (!toplevel)
    return;
  if (scale != m_viewScale) {
    m_viewScale = scale;
    wpe_toplevel_scale_changed(toplevel, scale);
  }
  if (size != m_viewSize) {
    m_viewSize = size;
    wpe_toplevel_resize(toplevel, size.width(), size.height());
  }
}

void WpeWebView::syncVisibility() {
  if (m_wpeView)
    wpe_view_set_visible(m_wpeView, isVisible() && m_active);
}

void WpeWebView::setActive(bool active) {
  if (active == m_active)
    return;
  WebView::setActive(active);
  syncVisibility();
}

void WpeWebView::setDiscarded(bool discarded) {
  if (discarded == m_discarded)
    return;
  m_discarded = discarded;
  if (discarded) {
    freeView();
    m_frame = QImage();
    m_frameDamage = QRegion();
    updateLoading(false);
    updateLoadProgress(0);
    updateNavigationState(false, false);
    updateHoveredUrl(QString());
    update();
  }
  Q_EMIT discardedChanged();
  if (!discarded)
    ensureView();
}

// --- Navigation ----------------------------------------------------------

void WpeWebView::load(const QUrl& url) {
  const QByteArray u = url.toString(QUrl::FullyEncoded).toUtf8();
  webkit_web_view_load_uri(m_webView, u.constData());
}

void WpeWebView::setUrl(const QUrl& url) {
  if (m_discarded) {
    // Remembered; loaded when the view comes back.
    if (url != m_url) {
      m_url = url;
      Q_EMIT urlChanged();
    }
    return;
  }
  if (url != m_url) {
    m_url = url;
    Q_EMIT urlChanged();
  }
  if (!m_webView) {
    m_loadPending = true;
    ensureView();
    return;
  }
  load(url);
}

void WpeWebView::goBack() {
  if (m_webView)
    webkit_web_view_go_back(m_webView);
}

void WpeWebView::goForward() {
  if (m_webView)
    webkit_web_view_go_forward(m_webView);
}

void WpeWebView::reload() {
  if (m_discarded) {
    setDiscarded(false);
    return;
  }
  if (!m_webView)
    return;
  // A view whose web process ended has no page: load the URL again.
  const char* uri = webkit_web_view_get_uri(m_webView);
  if (m_terminated || !uri || !*uri)
    load(m_url);
  else
    webkit_web_view_reload(m_webView);
}

void WpeWebView::reloadIgnoringCache() {
  if (m_discarded) {
    setDiscarded(false);
    return;
  }
  if (m_webView)
    webkit_web_view_reload_bypass_cache(m_webView);
}

void WpeWebView::terminateWebProcess() {
  if (m_webView)
    webkit_web_view_terminate_web_process(m_webView);
}

void WpeWebView::stop() {
  if (m_webView)
    webkit_web_view_stop_loading(m_webView);
}

QVariantList WpeWebView::navigationHistory() const {
  QVariantList entries;
  if (!m_webView)
    return entries;
  WebKitBackForwardList* list = webkit_web_view_get_back_forward_list(m_webView);
  auto add = [&entries](WebKitBackForwardListItem* item, bool current) {
    entries.append(QVariantMap{
        {QStringLiteral("url"),
         QUrl(QString::fromUtf8(webkit_back_forward_list_item_get_uri(item)))},
        {QStringLiteral("title"),
         QString::fromUtf8(webkit_back_forward_list_item_get_title(item))},
        {QStringLiteral("current"), current},
    });
  };
  // The back list comes newest first.
  GList* back = webkit_back_forward_list_get_back_list(list);
  for (GList* l = g_list_last(back); l; l = l->prev)
    add(WEBKIT_BACK_FORWARD_LIST_ITEM(l->data), false);
  g_list_free(back);
  if (auto* current = webkit_back_forward_list_get_current_item(list))
    add(current, true);
  GList* forward = webkit_back_forward_list_get_forward_list(list);
  for (GList* l = forward; l; l = l->next)
    add(WEBKIT_BACK_FORWARD_LIST_ITEM(l->data), false);
  g_list_free(forward);
  return entries;
}

bool WpeWebView::goToHistoryEntry(int index) {
  if (!m_webView)
    return false;
  WebKitBackForwardList* list = webkit_web_view_get_back_forward_list(m_webView);
  const int backLength = int(webkit_back_forward_list_get_length(list)) -
                         int(g_list_length(webkit_back_forward_list_get_forward_list(list))) - 1;
  WebKitBackForwardListItem* item = webkit_back_forward_list_get_nth_item(list, index - backLength);
  if (!item)
    return false;
  webkit_web_view_go_to_back_forward_list_item(m_webView, item);
  return true;
}

void WpeWebView::setZoomFactor(double zoom) {
  zoom = qBound(0.25, zoom, 5.0);
  if (qFuzzyCompare(zoom, m_zoomFactor))
    return;
  m_zoomFactor = zoom;
  if (m_webView)
    webkit_web_view_set_zoom_level(m_webView, zoom);
  Q_EMIT zoomFactorChanged();
}

void WpeWebView::setAudioMuted(bool muted) {
  if (muted == m_audioMuted)
    return;
  m_audioMuted = muted;
  if (m_webView)
    webkit_web_view_set_is_muted(m_webView, muted);
  Q_EMIT audioMutedChanged();
}

// --- Scripting -----------------------------------------------------------

void WpeWebView::evaluateJavaScript(const QString& script, const QJSValue& callback) {
  if (!m_webView) {
    callJs(this, callback, QVariant(), QStringLiteral("no page"));
    return;
  }
  // As a function body, so that a returned promise is awaited; the script
  // itself is evaluated in global scope (indirect eval), as a console or
  // CDP's Runtime.evaluate would, for its completion value.
  GVariantDict args;
  g_variant_dict_init(&args, nullptr);
  const QByteArray s = script.toUtf8();
  g_variant_dict_insert(&args, "__cefqmlScript", "s", s.constData());
  struct Pending {
    QPointer<WpeWebView> view;
    QJSValue callback;
  };
  auto* pending = new Pending{this, callback};
  webkit_web_view_call_async_javascript_function(
      m_webView, "return (0, eval)(__cefqmlScript);", -1, g_variant_dict_end(&args), nullptr,
      nullptr, nullptr,
      [](GObject* source, GAsyncResult* result, gpointer data) {
        std::unique_ptr<Pending> p(static_cast<Pending*>(data));
        GError* error = nullptr;
        JSCValue* value = webkit_web_view_call_async_javascript_function_finish(
            WEBKIT_WEB_VIEW(source), result, &error);
        if (!p->view) {
          g_clear_error(&error);
          g_clear_object(&value);
          return;
        }
        if (error) {
          callJs(p->view, p->callback, QVariant(), QString::fromUtf8(error->message));
          g_error_free(error);
          return;
        }
        const QVariant v = jscToVariant(value);
        g_clear_object(&value);
        callJs(p->view, p->callback, v, QString());
      },
      pending);
}

void WpeWebView::onScriptMessage(WebKitUserContentManager*, gpointer value, gpointer p) {
  WpeWebView* v = self(p);
  const QVariantMap m = jscToVariant(JSC_VALUE(value)).toMap();
  const QString type = m.value(QStringLiteral("t")).toString();
  if (type == QLatin1String("console")) {
    Q_EMIT v->consoleMessage(qBound(0, m.value(QStringLiteral("level")).toInt(), 3),
                             m.value(QStringLiteral("message")).toString(),
                             m.value(QStringLiteral("source")).toString(),
                             m.value(QStringLiteral("line")).toInt());
  } else if (type == QLatin1String("editable")) {
    const bool e = m.value(QStringLiteral("value")).toBool();
    if (e != v->m_editableFocused) {
      v->m_editableFocused = e;
      Q_EMIT v->editableFocusedChanged();
    }
  }
}

// --- Find and edit ---------------------------------------------------------

void WpeWebView::find(const QString& text, bool forward, bool matchCase) {
  if (!m_webView || text.isEmpty()) {
    stopFinding(true);
    Q_EMIT findResult(0, 0, true);
    return;
  }
  WebKitFindController* finder = webkit_web_view_get_find_controller(m_webView);
  if (text == m_findText && matchCase == m_findMatchCase && m_findCount > 0) {
    if (forward) {
      m_findActive = m_findActive % m_findCount + 1;
      webkit_find_controller_search_next(finder);
    } else {
      m_findActive = m_findActive <= 1 ? m_findCount : m_findActive - 1;
      webkit_find_controller_search_previous(finder);
    }
    return;
  }
  m_findText = text;
  m_findMatchCase = matchCase;
  m_findCount = 0;
  m_findActive = 0;
  unsigned options = WEBKIT_FIND_OPTIONS_WRAP_AROUND;
  if (!matchCase)
    options |= WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE;
  if (!forward)
    options |= WEBKIT_FIND_OPTIONS_BACKWARDS;
  const QByteArray t = text.toUtf8();
  webkit_find_controller_search(finder, t.constData(), options, G_MAXUINT);
}

void WpeWebView::stopFinding(bool) {
  m_findText.clear();
  m_findCount = 0;
  m_findActive = 0;
  if (m_webView)
    webkit_find_controller_search_finish(webkit_web_view_get_find_controller(m_webView));
}

void WpeWebView::onFoundText(gpointer, unsigned count, gpointer p) {
  WpeWebView* v = self(p);
  if (v->m_findText.isEmpty())
    return;
  v->m_findCount = int(count);
  if (v->m_findActive <= 0 || v->m_findActive > v->m_findCount)
    v->m_findActive = 1;
  Q_EMIT v->findResult(v->m_findCount, v->m_findActive, true);
}

void WpeWebView::onFailedToFindText(gpointer, gpointer p) {
  WpeWebView* v = self(p);
  if (v->m_findText.isEmpty())
    return;
  v->m_findCount = 0;
  v->m_findActive = 0;
  Q_EMIT v->findResult(0, 0, true);
}

void WpeWebView::onCountedMatches(gpointer, unsigned, gpointer) {}

void WpeWebView::editingCommand(const char* command) {
  if (m_webView)
    webkit_web_view_execute_editing_command(m_webView, command);
}

void WpeWebView::copy() { editingCommand(WEBKIT_EDITING_COMMAND_COPY); }
void WpeWebView::cut() { editingCommand(WEBKIT_EDITING_COMMAND_CUT); }
void WpeWebView::paste() { editingCommand(WEBKIT_EDITING_COMMAND_PASTE); }
void WpeWebView::selectAll() { editingCommand(WEBKIT_EDITING_COMMAND_SELECT_ALL); }
void WpeWebView::undo() { editingCommand(WEBKIT_EDITING_COMMAND_UNDO); }
void WpeWebView::redo() { editingCommand(WEBKIT_EDITING_COMMAND_REDO); }

// --- WebKitWebView signals -------------------------------------------------

void WpeWebView::onLoadChanged(WebKitWebView* view, int event, gpointer p) {
  WpeWebView* v = self(p);
  switch (event) {
    case WEBKIT_LOAD_STARTED:
      v->m_terminated = false;
      v->m_mixedContent = false;
      v->updateLoading(true);
      break;
    case WEBKIT_LOAD_COMMITTED:
      // As with CEF, loadStarted means the new document committed.
      onUriChanged(view, nullptr, p);
      Q_EMIT v->loadStarted(v->m_url);
      v->updateSecurity();
      break;
    case WEBKIT_LOAD_FINISHED: {
      int status = 0;
      if (auto* resource = webkit_web_view_get_main_resource(view)) {
        if (auto* response = webkit_web_resource_get_response(resource))
          status = int(webkit_uri_response_get_status_code(response));
      }
      v->updateLoadProgress(1.0);
      v->updateLoading(false);
      Q_EMIT v->loadFinished(v->m_url, status);
      break;
    }
    default:
      break;
  }
}

gboolean WpeWebView::onLoadFailed(WebKitWebView*, int, const char* uri, GError* error,
                                  gpointer p) {
  WpeWebView* v = self(p);
  Q_EMIT v->loadFailed(error ? error->code : 0,
                       error ? QString::fromUtf8(error->message) : QString(),
                       QUrl(QString::fromUtf8(uri)));
  return FALSE;  // WebKit shows its error page
}

void WpeWebView::onUriChanged(WebKitWebView* view, gpointer, gpointer p) {
  WpeWebView* v = self(p);
  const char* uri = webkit_web_view_get_uri(view);
  // No page (the web process ended): keep the last URL for reload().
  if (!uri || !*uri)
    return;
  const QUrl u(QString::fromUtf8(uri));
  if (u != v->m_url) {
    v->m_url = u;
    Q_EMIT v->urlChanged();
  }
}

void WpeWebView::onTitleChanged(WebKitWebView* view, gpointer, gpointer p) {
  WpeWebView* v = self(p);
  const char* uri = webkit_web_view_get_uri(view);
  if (!uri || !*uri)
    return;  // no page: keep the last title
  const QString t = QString::fromUtf8(webkit_web_view_get_title(view));
  if (t != v->m_title) {
    v->m_title = t;
    Q_EMIT v->titleChanged();
  }
}

void WpeWebView::onProgressChanged(WebKitWebView* view, gpointer, gpointer p) {
  self(p)->updateLoadProgress(webkit_web_view_get_estimated_load_progress(view));
}

void WpeWebView::onHistoryChanged(gpointer, gpointer, gpointer, gpointer p) {
  WpeWebView* v = self(p);
  if (v->m_webView)
    v->updateNavigationState(webkit_web_view_can_go_back(v->m_webView),
                             webkit_web_view_can_go_forward(v->m_webView));
}

void WpeWebView::onMouseTargetChanged(WebKitWebView*, gpointer hitTest, unsigned, gpointer p) {
  auto* result = WEBKIT_HIT_TEST_RESULT(hitTest);
  const char* link = webkit_hit_test_result_context_is_link(result)
                         ? webkit_hit_test_result_get_link_uri(result)
                         : nullptr;
  self(p)->updateHoveredUrl(link ? QString::fromUtf8(link) : QString());
}

gpointer WpeWebView::onCreate(WebKitWebView*, gpointer navigationAction, gpointer p) {
  WpeWebView* v = self(p);
  auto* action = static_cast<WebKitNavigationAction*>(navigationAction);
  const QUrl url(QString::fromUtf8(
      webkit_uri_request_get_uri(webkit_navigation_action_get_request(action))));
  const bool gesture = webkit_navigation_action_is_user_gesture(action);
  const bool middle = webkit_navigation_action_get_mouse_button(action) == WPE_BUTTON_MIDDLE;
  static const QMetaMethod sig = QMetaMethod::fromSignal(&WebView::newWindowRequested);
  // Outside of WebKit's signal emission: handlers may create views.
  QMetaObject::invokeMethod(v, [v, url, gesture, middle] {
    if (v->isSignalConnected(sig))
      Q_EMIT v->newWindowRequested(url, gesture, middle);
    else
      v->setUrl(url);
  }, Qt::QueuedConnection);
  return nullptr;  // no WebKit-created view
}

void WpeWebView::onClose(WebKitWebView*, gpointer p) {
  WpeWebView* v = self(p);
  QMetaObject::invokeMethod(v, &WebView::closeRequested, Qt::QueuedConnection);
}

void WpeWebView::onTerminated(WebKitWebView*, int reason, gpointer p) {
  WpeWebView* v = self(p);
  static const char* const kReasons[] = {"crashed", "exceeded memory limit",
                                         "terminated by the application"};
  const QString r = QString::fromLatin1(reason >= 0 && reason < 3 ? kReasons[reason] : "unknown");
  v->m_terminated = true;
  v->updateLoading(false);
  Q_EMIT v->renderProcessTerminated(reason, r);
}

gboolean WpeWebView::onContextMenu(WebKitWebView*, gpointer menu, gpointer hitTest, gpointer p) {
  WpeWebView* v = self(p);
  auto* result = WEBKIT_HIT_TEST_RESULT(hitTest);
  int x = 0, y = 0;
  webkit_context_menu_get_position(WEBKIT_CONTEXT_MENU(menu), &x, &y);
  const char* link = webkit_hit_test_result_context_is_link(result)
                         ? webkit_hit_test_result_get_link_uri(result)
                         : nullptr;
  const bool editable = webkit_hit_test_result_context_is_editable(result);
  const QUrl linkUrl = link ? QUrl(QString::fromUtf8(link)) : QUrl();
  if (webkit_hit_test_result_context_is_selection(result)) {
    // WebKit does not pass the selected text: ask the page.
    webkit_web_view_evaluate_javascript(
        v->m_webView, "String(window.getSelection())", -1, nullptr, nullptr, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer data) {
          auto* ctx = static_cast<std::tuple<QPointer<WpeWebView>, qreal, qreal, QUrl, bool>*>(data);
          std::unique_ptr<std::remove_pointer_t<decltype(ctx)>> owned(ctx);
          JSCValue* value =
              webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), res, nullptr);
          QString text;
          if (value) {
            char* s = jsc_value_to_string(value);
            text = QString::fromUtf8(s);
            g_free(s);
            g_object_unref(value);
          }
          auto& [view, x, y, link, editable] = *ctx;
          if (view)
            Q_EMIT view->contextMenuRequested(x, y, link, text, editable);
        },
        new std::tuple<QPointer<WpeWebView>, qreal, qreal, QUrl, bool>(v, x, y, linkUrl,
                                                                       editable));
  } else {
    Q_EMIT v->contextMenuRequested(x, y, linkUrl, QString(), editable);
  }
  return TRUE;  // the frame shows its own menu
}

gboolean WpeWebView::onEnterFullscreen(WebKitWebView*, gpointer p) {
  WpeWebView* v = self(p);
  if (!v->m_fullscreen) {
    v->m_fullscreen = true;
    Q_EMIT v->fullscreenChanged();
  }
  return FALSE;
}

gboolean WpeWebView::onLeaveFullscreen(WebKitWebView*, gpointer p) {
  WpeWebView* v = self(p);
  if (v->m_fullscreen) {
    v->m_fullscreen = false;
    Q_EMIT v->fullscreenChanged();
  }
  return FALSE;
}

void WpeWebView::onInsecureContent(WebKitWebView*, int, gpointer p) {
  WpeWebView* v = self(p);
  v->m_mixedContent = true;
  v->updateSecurity();
}

void WpeWebView::updateSecurity() {
  QVariantMap cert;
  bool secure = false;
  GTlsCertificate* certificate = nullptr;
  GTlsCertificateFlags flags = GTlsCertificateFlags(0);
  if (m_webView && webkit_web_view_get_tls_info(m_webView, &certificate, &flags) && certificate) {
    static const std::pair<GTlsCertificateFlags, const char*> kErrors[] = {
        {G_TLS_CERTIFICATE_UNKNOWN_CA, "authority-invalid"},
        {G_TLS_CERTIFICATE_BAD_IDENTITY, "common-name-invalid"},
        {G_TLS_CERTIFICATE_NOT_ACTIVATED, "date-invalid"},
        {G_TLS_CERTIFICATE_EXPIRED, "date-invalid"},
        {G_TLS_CERTIFICATE_REVOKED, "revoked"},
        {G_TLS_CERTIFICATE_INSECURE, "weak-signature-algorithm"},
        {G_TLS_CERTIFICATE_GENERIC_ERROR, "invalid"},
    };
    QStringList errors;
    for (const auto& [bit, name] : kErrors) {
      if ((flags & bit) && !errors.contains(QLatin1String(name)))
        errors << QString::fromLatin1(name);
    }
    cert.insert(QStringLiteral("errors"), errors);
    cert.insert(QStringLiteral("mixedContent"), m_mixedContent);
    gchar* subject = nullptr;
    gchar* issuer = nullptr;
    GDateTime* from = nullptr;
    GDateTime* to = nullptr;
    g_object_get(certificate, "subject-name", &subject, "issuer-name", &issuer,
                 "not-valid-before", &from, "not-valid-after", &to, nullptr);
    // Distinguished names: keep the CN (O as the organization).
    auto field = [](const gchar* dn, const char* key) {
      const QString s = QString::fromUtf8(dn);
      for (const QString& part : s.split(QLatin1Char(','))) {
        const QString p = part.trimmed();
        if (p.startsWith(QLatin1String(key) + QLatin1Char('=')))
          return p.mid(int(strlen(key)) + 1);
      }
      return QString();
    };
    cert.insert(QStringLiteral("subject"), field(subject, "CN"));
    cert.insert(QStringLiteral("issuer"), field(issuer, "CN"));
    const QString org = field(subject, "O");
    if (!org.isEmpty())
      cert.insert(QStringLiteral("organization"), org);
    auto date = [](GDateTime* t) {
      return t ? QDateTime::fromSecsSinceEpoch(g_date_time_to_unix(t), Qt::UTC) : QDateTime();
    };
    cert.insert(QStringLiteral("validFrom"), date(from));
    cert.insert(QStringLiteral("validTo"), date(to));
    g_free(subject);
    g_free(issuer);
    if (from) g_date_time_unref(from);
    if (to) g_date_time_unref(to);
    const QString scheme = m_url.scheme();
    secure = errors.isEmpty() && !m_mixedContent &&
             (scheme == QLatin1String("https") || scheme == QLatin1String("wss"));
  }
  if (secure == m_secure && cert == m_certificate)
    return;
  m_secure = secure;
  m_certificate = cert;
  Q_EMIT securityChanged();
}

// --- Frames ----------------------------------------------------------------

bool WpeWebView::wpeRenderBuffer(WPEBuffer* buffer, const WPERectangle* damage,
                                 unsigned nDamage, GError** error) {
  const int w = wpe_buffer_get_width(buffer);
  const int h = wpe_buffer_get_height(buffer);
  GBytes* bytes = nullptr;
  int stride = w * 4;
  if (WPE_IS_BUFFER_SHM(buffer)) {
    auto* shm = WPE_BUFFER_SHM(buffer);
    if (wpe_buffer_shm_get_format(shm) != WPE_PIXEL_FORMAT_ARGB8888) {
      g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED,
                          "unsupported pixel format");
      return FALSE;
    }
    bytes = g_bytes_ref(wpe_buffer_shm_get_data(shm));
    stride = int(wpe_buffer_shm_get_stride(shm));
  } else {
    // A GPU buffer (not requested by this display, but possible): read it
    // back. Rows come unpadded.
    bytes = wpe_buffer_import_to_pixels(buffer, error);
    if (!bytes)
      return FALSE;
    bytes = g_bytes_ref(bytes);
  }
  gsize size = 0;
  const auto* src = static_cast<const uchar*>(g_bytes_get_data(bytes, &size));
  if (!src || size < gsize(stride) * gsize(h - 1) + gsize(w) * 4) {
    g_bytes_unref(bytes);
    g_set_error_literal(error, WPE_VIEW_ERROR, WPE_VIEW_ERROR_RENDER_FAILED, "short buffer");
    return FALSE;
  }

  QRegion dirty;
  const QRect bounds(0, 0, w, h);
  if (m_frame.size() != QSize(w, h) || nDamage == 0) {
    dirty = bounds;
  } else {
    for (unsigned i = 0; i < nDamage; i++)
      dirty += QRect(damage[i].x, damage[i].y, damage[i].width, damage[i].height) & bounds;
  }
  if (m_frame.size() != QSize(w, h))
    m_frame = QImage(w, h, QImage::Format_ARGB32_Premultiplied);
  // Copy the changed rows (whole rows: cheaper than many narrow copies).
  for (const QRect& r : dirty) {
    for (int y = r.top(); y <= r.bottom(); y++)
      std::memcpy(m_frame.scanLine(y) + r.left() * 4, src + gsize(y) * stride + r.left() * 4,
                  size_t(r.width()) * 4);
  }
  g_bytes_unref(bytes);
  m_frameDamage += dirty;
  m_frameScale = m_wpeView ? wpe_view_get_scale(m_wpeView) : 1.0;

  // Hand back the previous buffer, if Qt has not presented it yet.
  frameDone();
  m_pendingBuffer = WPE_BUFFER(g_object_ref(buffer));
  m_frameTimeout.start();
  m_frameCount++;
  Q_EMIT frameSwapped();
  update();
  return TRUE;
}

void WpeWebView::frameDone() {
  WPEBuffer* buffer = std::exchange(m_pendingBuffer, nullptr);
  if (!buffer)
    return;
  m_frameTimeout.stop();
  if (m_wpeView) {
    // The pixels were copied out: WebKit may reuse the buffer right away.
    wpe_view_buffer_rendered(m_wpeView, buffer);
    wpe_view_buffer_released(m_wpeView, buffer);
  }
  g_object_unref(buffer);
}

void WpeWebView::wpeSetCursor(const char* name) {
  setCursor(QCursor(cursorShape(name)));
}

QSGNode* WpeWebView::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
  auto* node = static_cast<FrameNode*>(old);
  if (m_frame.isNull()) {
    delete node;
    return nullptr;
  }
  if (!node) {
    node = new FrameNode;
    m_frameDamage = QRect(QPoint(), m_frame.size());
  }
  if (!m_frameDamage.isEmpty()) {
    node->setImage(window(), m_frame, m_frameDamage, false);
    m_frameDamage = QRegion();
  }
  reportFramePath(FrameNode::pathName(node->path()));
  // The frame keeps its device-pixel size while a resize is in flight.
  const qreal scale = m_frameScale > 0 ? m_frameScale : dpr();
  node->setRect(0, 0, m_frame.width() / scale, m_frame.height() / scale);
  return node;
}

void WpeWebView::releaseResources() {
  WebView::releaseResources();
  // The node goes with the scene graph: upload everything next time.
  m_frameDamage = QRect(QPoint(), m_frame.size());
}

// --- Input -----------------------------------------------------------------

void WpeWebView::pointerMove(QPointF pos, Qt::KeyboardModifiers mods, unsigned time, int type) {
  if (!m_wpeView)
    return;
  WPEEvent* event = wpe_event_pointer_move_new(type ? WPEEventType(type) : WPE_EVENT_POINTER_MOVE,
                                               m_wpeView, WPE_INPUT_SOURCE_MOUSE, time,
                                               wpeModifiers(mods, m_buttons), pos.x(), pos.y(),
                                               0, 0);
  wpe_view_event(m_wpeView, event);
  wpe_event_unref(event);
}

void WpeWebView::pointerButton(bool down, Qt::MouseButton button, QPointF pos,
                               Qt::KeyboardModifiers mods, unsigned time, int pressCount) {
  const unsigned b = wpeButton(button);
  if (!m_wpeView || !b)
    return;
  if (down)
    m_buttons |= button;
  else
    m_buttons &= ~button;
  // WPE wants a press count on button presses only.
  if (!down)
    pressCount = 0;
  else if (pressCount <= 0)
    pressCount = int(wpe_view_compute_press_count(m_wpeView, pos.x(), pos.y(), b, time));
  WPEEvent* event = wpe_event_pointer_button_new(
      down ? WPE_EVENT_POINTER_DOWN : WPE_EVENT_POINTER_UP, m_wpeView, WPE_INPUT_SOURCE_MOUSE,
      time, wpeModifiers(mods, m_buttons), b, pos.x(), pos.y(), unsigned(pressCount));
  wpe_view_event(m_wpeView, event);
  wpe_event_unref(event);
}

void WpeWebView::key(bool down, int qtKey, Qt::KeyboardModifiers mods, const QString& text,
                     unsigned keyval, unsigned keycode, unsigned time) {
  if (!m_wpeView)
    return;
  if (!keyval)
    keyval = keyvalFor(qtKey, mods, text);
  if (!keycode)
    keycode = keycodeFor(keyval);
  WPEEvent* event = wpe_event_keyboard_new(
      down ? WPE_EVENT_KEYBOARD_KEY_DOWN : WPE_EVENT_KEYBOARD_KEY_UP, m_wpeView,
      WPE_INPUT_SOURCE_KEYBOARD, time, wpeModifiers(mods), keycode, keyval);
  wpe_view_event(m_wpeView, event);
  wpe_event_unref(event);
}

void WpeWebView::mousePressEvent(QMouseEvent* e) {
  forceActiveFocus(Qt::MouseFocusReason);
  pointerButton(true, e->button(), e->position(), e->modifiers(), unsigned(e->timestamp()), 0);
  e->accept();
}

void WpeWebView::mouseReleaseEvent(QMouseEvent* e) {
  pointerButton(false, e->button(), e->position(), e->modifiers(), unsigned(e->timestamp()), 0);
  e->accept();
}

void WpeWebView::mouseMoveEvent(QMouseEvent* e) {
  pointerMove(e->position(), e->modifiers(), unsigned(e->timestamp()));
  e->accept();
}

void WpeWebView::hoverEnterEvent(QHoverEvent* e) {
  pointerMove(e->position(), e->modifiers(), unsigned(e->timestamp()), WPE_EVENT_POINTER_ENTER);
}

void WpeWebView::hoverMoveEvent(QHoverEvent* e) {
  pointerMove(e->position(), e->modifiers(), unsigned(e->timestamp()));
}

void WpeWebView::hoverLeaveEvent(QHoverEvent* e) {
  pointerMove(e->position(), e->modifiers(), unsigned(e->timestamp()), WPE_EVENT_POINTER_LEAVE);
}

void WpeWebView::wheelEvent(QWheelEvent* e) {
  if (!m_wpeView)
    return;
  const QPoint pixels = e->pixelDelta();
  const bool precise = !pixels.isNull();
  // WebKit takes wheel notches (it scales them to pixels) or pixels.
  const QPointF delta = precise ? QPointF(pixels) : e->angleDelta().toPointF() / 120.0;
  WPEEvent* event = wpe_event_scroll_new(m_wpeView, WPE_INPUT_SOURCE_MOUSE,
                                         unsigned(e->timestamp()),
                                         wpeModifiers(e->modifiers(), m_buttons), delta.x(),
                                         delta.y(), precise, FALSE, e->position().x(),
                                         e->position().y());
  wpe_view_event(m_wpeView, event);
  wpe_event_unref(event);
  e->accept();
}

void WpeWebView::keyPressEvent(QKeyEvent* e) {
  key(true, e->key(), e->modifiers(), e->text(), e->nativeVirtualKey(), e->nativeScanCode(),
      unsigned(e->timestamp()));
  e->accept();
}

void WpeWebView::keyReleaseEvent(QKeyEvent* e) {
  key(false, e->key(), e->modifiers(), e->text(), e->nativeVirtualKey(), e->nativeScanCode(),
      unsigned(e->timestamp()));
  e->accept();
}

void WpeWebView::focusInEvent(QFocusEvent* e) {
  WebView::focusInEvent(e);
  if (m_wpeView)
    wpe_view_focus_in(m_wpeView);
}

void WpeWebView::focusOutEvent(QFocusEvent* e) {
  WebView::focusOutEvent(e);
  if (m_wpeView)
    wpe_view_focus_out(m_wpeView);
}

void WpeWebView::sendMouseClick(qreal x, qreal y, int button, int modifiers, int clickCount) {
  forceActiveFocus(Qt::MouseFocusReason);
  const auto mods = Qt::KeyboardModifiers(modifiers);
  const unsigned time = eventTime();
  pointerMove({x, y}, mods, time);
  for (int i = 1; i <= std::max(1, clickCount); i++) {
    pointerButton(true, Qt::MouseButton(button), {x, y}, mods, time, i);
    pointerButton(false, Qt::MouseButton(button), {x, y}, mods, time, i);
  }
}

void WpeWebView::sendMouseMove(qreal x, qreal y, int modifiers) {
  pointerMove({x, y}, Qt::KeyboardModifiers(modifiers), eventTime());
}

void WpeWebView::sendMouseWheel(qreal x, qreal y, int deltaX, int deltaY, int modifiers,
                                bool pixels) {
  if (!m_wpeView)
    return;
  const QPointF delta = pixels ? QPointF(deltaX, deltaY) : QPointF(deltaX, deltaY) / 120.0;
  WPEEvent* event = wpe_event_scroll_new(m_wpeView, WPE_INPUT_SOURCE_MOUSE, eventTime(),
                                         wpeModifiers(Qt::KeyboardModifiers(modifiers)),
                                         delta.x(), delta.y(), pixels, FALSE, x, y);
  wpe_view_event(m_wpeView, event);
  wpe_event_unref(event);
}

void WpeWebView::sendKey(int k, int modifiers, const QString& text) {
  const auto mods = Qt::KeyboardModifiers(modifiers);
  const unsigned time = eventTime();
  key(true, k, mods, text, 0, 0, time);
  key(false, k, mods, text, 0, 0, time);
}
