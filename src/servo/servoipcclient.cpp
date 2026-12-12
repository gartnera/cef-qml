// The servo_qml API implemented over a socket to servo-qml-host (see
// servoapi.h and ipc/protocol.h). Runs on the GUI thread.

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QProcess>

#include <cerrno>
#include <cstring>
#include <utility>
#include <vector>

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "ipc/channel.h"
#include "ipc/protocol.h"
#include "servoapi.h"
#include "servoqmlconfig.h"

using servoipc::Channel;
using servoipc::Msg;
using servoipc::pack;
using servoipc::Reader;

namespace {

quint16 u16(Msg m) {
  return quint16(m);
}

const char* cstr(const QByteArray& s) {
  return s.isNull() ? nullptr : s.constData();
}

struct Buffer {
  uchar* data = nullptr;
  size_t size = 0;
};

struct View {
  quint32 id = 0;
  int generation = 0;  // host generation it belongs to
  ServoQmlViewCallbacks callbacks{};
  void* user = nullptr;
  Buffer buffers[2];
  bool lost = false;  // `crashed` delivered for a lost host

  ~View() {
    for (Buffer& b : buffers)
      if (b.data)
        ::munmap(b.data, b.size);
  }
};

struct Evaluation {
  ServoQmlJsCallback done = nullptr;
  void* user = nullptr;
  quint32 view = 0;
};

View* asView(ServoQmlView* v) {
  return reinterpret_cast<View*>(v);
}

// The plugin's directory, and the host next to it or in the runtime
// directory (the installed plugin's RUNPATH, compiled in).
QString findHost() {
  const QString fromEnv = qEnvironmentVariable("SERVO_QML_HOST");
  if (!fromEnv.isEmpty())
    return fromEnv;
  Dl_info info{};
  QStringList dirs;
  if (::dladdr(reinterpret_cast<void*>(&servoIpcApi), &info) && info.dli_fname) {
    const QString pluginDir = QFileInfo(QString::fromLocal8Bit(info.dli_fname)).absolutePath();
    dirs << pluginDir;
    for (QString entry : QString::fromUtf8(SERVO_QML_HOST_RPATH).split(QLatin1Char(':'))) {
      entry.replace(QLatin1String("$ORIGIN"), pluginDir);
      if (!entry.isEmpty())
        dirs << entry;
    }
  }
  for (const QString& dir : std::as_const(dirs)) {
    const QString path = QDir(dir).absoluteFilePath(QStringLiteral("servo-qml-host"));
    if (QFileInfo(path).isExecutable())
      return path;
  }
  return QString();
}

class Client {
 public:
  bool init(const ServoQmlConfig* config);
  void spin();
  void shutdown();
  bool running() const { return m_running; }

  View* viewNew(uint32_t w, uint32_t h, float scale, const char* url,
                const ServoQmlViewCallbacks* callbacks, void* user);
  void viewFree(View* view);
  // Sends to the host if `view` belongs to the running one.
  void send(View* view, Msg type, const QByteArray& payload);
  void evaluate(View* view, const char* script, ServoQmlJsCallback done, void* user);
  qint64 processId() const {
    return m_process ? m_process->processId() : 0;
  }
  void crashForTesting() {
    if (m_channel)
      m_channel->send(u16(Msg::CrashForTesting));
  }

 private:
  void lost();
  void dispatch(Channel::Message& m, bool deliverFrame);
  void stopProcess();

  ServoQmlConfig m_config{};
  QByteArray m_configDir;
  QByteArray m_certificatePath;
  QObject m_context;  // receiver for connections
  QProcess* m_process = nullptr;
  Channel* m_channel = nullptr;
  bool m_running = false;
  bool m_shutDown = false;
  int m_generation = 0;
  quint32 m_nextView = 1;
  quint64 m_nextRequest = 1;
  QHash<quint32, View*> m_views;
  QHash<quint64, Evaluation> m_evaluations;
  std::vector<Channel::Message> m_pending;  // to dispatch in spin()
};

Client& client() {
  static Client* c = new Client;  // never deleted: see ServoEngine
  return *c;
}

bool Client::init(const ServoQmlConfig* config) {
  if (m_running || m_shutDown)
    return false;
  m_config = *config;
  m_configDir = config->config_dir ? QByteArray(config->config_dir) : QByteArray();
  m_certificatePath =
      config->certificate_path ? QByteArray(config->certificate_path) : QByteArray();

  const QString host = findHost();
  if (host.isEmpty()) {
    qWarning("ServoWebView: servo-qml-host not found (set SERVO_QML_HOST, or "
             "SERVO_QML_IN_PROCESS=1 to run Servo in this process)");
    return false;
  }
  int sv[2];
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
    qWarning("ServoWebView: socketpair: %s", strerror(errno));
    return false;
  }
  const int childFd = sv[1];
  auto* process = new QProcess;
  process->setProgram(host);
  process->setArguments({QStringLiteral("--ipc-fd=3")});
  process->setProcessChannelMode(QProcess::ForwardedChannels);
  process->setChildProcessModifier([childFd] {
    // In the child, between fork and exec: async-signal-safe calls only.
    if (childFd == 3)
      ::fcntl(3, F_SETFD, 0);
    else
      ::dup2(childFd, 3);
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);  // do not outlive the application
  });
  process->start();
  const bool started = process->waitForStarted(10000);
  ::close(childFd);
  if (!started) {
    qWarning("ServoWebView: cannot start %s: %s", qPrintable(host),
             qPrintable(process->errorString()));
    ::close(sv[0]);
    delete process;
    return false;
  }
  m_process = process;
  m_channel = new Channel(sv[0]);
  ++m_generation;
  QObject::connect(m_channel, &Channel::messagesReady, &m_context, [this] {
    if (m_config.wake)
      m_config.wake(m_config.user);
  });
  QObject::connect(m_channel, &Channel::disconnected, &m_context, [this] { lost(); });

  m_channel->send(u16(Msg::Init), pack(m_configDir, m_certificatePath));
  bool ok = false;
  if (m_channel->waitFor(u16(Msg::InitDone), 120000)) {
    for (Channel::Message& m : m_channel->take()) {
      if (m.type == u16(Msg::InitDone))
        Reader(m.payload) >> ok;
      else
        m_pending.push_back(std::move(m));
    }
  }
  if (!ok) {
    qWarning("ServoWebView: servo-qml-host failed to start Servo");
    stopProcess();
    return false;
  }
  m_running = true;
  return true;
}

void Client::stopProcess() {
  // Closes the socket: the host exits on EOF. Deferred: this may run inside
  // one of the channel's own signals.
  if (m_channel) {
    QObject::disconnect(m_channel, nullptr, &m_context, nullptr);
    m_channel->deleteLater();
  }
  m_channel = nullptr;
  if (m_process) {
    if (!m_process->waitForFinished(5000)) {
      m_process->kill();
      m_process->waitForFinished(2000);
    }
    delete m_process;
    m_process = nullptr;
  }
  m_running = false;
}

void Client::lost() {
  if (!m_running)
    return;
  m_running = false;
  QString reason = QStringLiteral("Servo process exited");
  if (m_process) {
    m_process->waitForFinished(2000);
    if (m_process->state() != QProcess::NotRunning)
      reason = QStringLiteral("Servo process stopped answering");
    else if (m_process->exitStatus() == QProcess::CrashExit)
      reason = QStringLiteral("Servo process crashed");
    else
      reason = QStringLiteral("Servo process exited with code %1").arg(m_process->exitCode());
  }
  qWarning("ServoWebView: %s", qPrintable(reason));
  // Messages that made it out before the end are still delivered, then
  // every view of this host learns that it is gone.
  for (Channel::Message& m : m_channel->take())
    m_pending.push_back(std::move(m));
  stopProcess();
  const QByteArray r = reason.toUtf8();
  for (View* v : std::as_const(m_views)) {
    if (v->generation == m_generation && !v->lost)
      m_pending.push_back({u16(Msg::Crashed), pack(v->id, r), -1});
  }
  for (auto it = m_evaluations.begin(); it != m_evaluations.end(); ++it)
    m_pending.push_back(
        {u16(Msg::EvaluateResult), pack(it.key(), QByteArray(), r), -1});
  if (m_config.wake)
    m_config.wake(m_config.user);
}

void Client::spin() {
  if (m_channel)
    for (Channel::Message& m : m_channel->take())
      m_pending.push_back(std::move(m));
  std::vector<Channel::Message> messages = std::exchange(m_pending, {});
  // Only the newest frame of each view is worth copying.
  QHash<quint32, size_t> lastFrame;
  for (size_t i = 0; i < messages.size(); ++i) {
    if (messages[i].type == u16(Msg::Frame)) {
      quint32 id = 0;
      Reader(messages[i].payload) >> id;
      lastFrame[id] = i;
    }
  }
  for (size_t i = 0; i < messages.size(); ++i) {
    Channel::Message& m = messages[i];
    bool deliver = true;
    if (m.type == u16(Msg::Frame)) {
      quint32 id = 0;
      Reader(m.payload) >> id;
      deliver = lastFrame.value(id) == i;
    }
    dispatch(m, deliver);
  }
}

void Client::dispatch(Channel::Message& m, bool deliverFrame) {
  Reader in(m.payload);
  const Msg type = Msg(m.type);
  if (type == Msg::EvaluateResult) {
    quint64 request = 0;
    QByteArray json, error;
    in >> request >> json >> error;
    const Evaluation e = m_evaluations.take(request);
    if (e.done)
      e.done(e.user, cstr(json), cstr(error));
    return;
  }

  quint32 id = 0;
  in >> id;
  View* v = m_views.value(id);
  if (type == Msg::Frame) {
    quint8 buffer = 0;
    quint32 w = 0, h = 0;
    in >> buffer >> w >> h;
    if (v && buffer < 2) {
      Buffer& b = v->buffers[buffer];
      const size_t size = size_t(w) * size_t(h) * 4;
      if (m.fd >= 0) {
        if (b.data)
          ::munmap(b.data, b.size);
        void* p = ::mmap(nullptr, size, PROT_READ, MAP_SHARED, m.fd, 0);
        b.data = p == MAP_FAILED ? nullptr : static_cast<uchar*>(p);
        b.size = b.data ? size : 0;
      }
      if (deliverFrame && b.data && b.size >= size && v->callbacks.frame)
        v->callbacks.frame(v->user, b.data, w, h);
      // The callback may have freed the view.
      if (m_views.value(id) == v && m_channel && v->generation == m_generation)
        m_channel->send(u16(Msg::FrameAck), pack(id, buffer));
    }
    if (m.fd >= 0)
      ::close(m.fd);
    m.fd = -1;
    return;
  }
  if (m.fd >= 0) {
    ::close(m.fd);
    m.fd = -1;
  }
  if (!v)
    return;  // freed meanwhile
  const ServoQmlViewCallbacks& cb = v->callbacks;
  QByteArray s;
  switch (type) {
    case Msg::UrlChanged:
      in >> s;
      if (cb.url_changed) cb.url_changed(v->user, cstr(s));
      break;
    case Msg::TitleChanged:
      in >> s;
      if (cb.title_changed) cb.title_changed(v->user, cstr(s));
      break;
    case Msg::StatusText:
      in >> s;
      if (cb.status_text_changed) cb.status_text_changed(v->user, cstr(s));
      break;
    case Msg::LoadStatus: {
      qint32 status = 0;
      in >> status;
      if (cb.load_status_changed) cb.load_status_changed(v->user, status);
      break;
    }
    case Msg::History: {
      bool back = false, forward = false;
      in >> back >> forward;
      if (cb.history_changed) cb.history_changed(v->user, back, forward);
      break;
    }
    case Msg::Cursor: {
      qint32 cursor = 0;
      in >> cursor;
      if (cb.cursor_changed) cb.cursor_changed(v->user, cursor);
      break;
    }
    case Msg::Console: {
      qint32 level = 0;
      in >> level >> s;
      if (cb.console_message) cb.console_message(v->user, level, cstr(s));
      break;
    }
    case Msg::NewWindow:
      in >> s;
      if (cb.new_window_requested) cb.new_window_requested(v->user, cstr(s));
      break;
    case Msg::Crashed:
      in >> s;
      if (v->generation != m_generation || !m_running)
        v->lost = true;
      if (cb.crashed) cb.crashed(v->user, cstr(s));
      break;
    default:
      break;
  }
}

void Client::shutdown() {
  if (m_shutDown)
    return;
  m_shutDown = true;
  if (m_running && m_channel) {
    m_channel->send(u16(Msg::Shutdown));
    m_channel->waitFor(u16(Msg::ShutdownDone), 10000);
  }
  for (Channel::Message& m : m_pending)
    if (m.fd >= 0)
      ::close(m.fd);
  m_pending.clear();
  stopProcess();
}

View* Client::viewNew(uint32_t w, uint32_t h, float scale, const char* url,
                      const ServoQmlViewCallbacks* callbacks, void* user) {
  if (!m_running || !m_channel)
    return nullptr;
  auto* v = new View;
  v->id = m_nextView++;
  v->generation = m_generation;
  v->callbacks = *callbacks;
  v->user = user;
  m_views.insert(v->id, v);
  m_channel->send(u16(Msg::ViewNew),
                  pack(v->id, quint32(w), quint32(h), scale, url ? QByteArray(url) : QByteArray()));
  return v;
}

void Client::viewFree(View* v) {
  if (!v)
    return;
  send(v, Msg::ViewFree, pack(v->id));
  m_views.remove(v->id);
  for (auto it = m_evaluations.begin(); it != m_evaluations.end();) {
    if (it->view == v->id)
      it = m_evaluations.erase(it);
    else
      ++it;
  }
  delete v;
}

void Client::send(View* v, Msg type, const QByteArray& payload) {
  if (v && m_running && m_channel && v->generation == m_generation)
    m_channel->send(u16(type), payload);
}

void Client::evaluate(View* v, const char* script, ServoQmlJsCallback done, void* user) {
  if (!v || !m_running || v->generation != m_generation) {
    if (done)
      done(user, nullptr, "Servo is not running");
    return;
  }
  const quint64 request = m_nextRequest++;
  m_evaluations.insert(request, {done, user, v->id});
  m_channel->send(u16(Msg::Evaluate), pack(v->id, request, QByteArray(script)));
}

// --- the table ----------------------------------------------------------

bool apiInit(const ServoQmlConfig* config) { return client().init(config); }
void apiSpin() { client().spin(); }
void apiShutdown() { client().shutdown(); }
bool apiRunning() { return client().running(); }

ServoQmlView* apiViewNew(uint32_t w, uint32_t h, float scale, const char* url,
                         const ServoQmlViewCallbacks* callbacks, void* user) {
  return reinterpret_cast<ServoQmlView*>(client().viewNew(w, h, scale, url, callbacks, user));
}
void apiViewFree(ServoQmlView* v) { client().viewFree(asView(v)); }
bool apiLoad(ServoQmlView* v, const char* url) {
  client().send(asView(v), Msg::Load, pack(asView(v)->id, QByteArray(url)));
  return true;
}
void apiReload(ServoQmlView* v) { client().send(asView(v), Msg::Reload, pack(asView(v)->id)); }
void apiGoBack(ServoQmlView* v) { client().send(asView(v), Msg::GoBack, pack(asView(v)->id)); }
void apiGoForward(ServoQmlView* v) {
  client().send(asView(v), Msg::GoForward, pack(asView(v)->id));
}
void apiResize(ServoQmlView* v, uint32_t w, uint32_t h) {
  client().send(asView(v), Msg::Resize, pack(asView(v)->id, quint32(w), quint32(h)));
}
void apiSetScale(ServoQmlView* v, float scale) {
  client().send(asView(v), Msg::SetScale, pack(asView(v)->id, scale));
}
void apiSetZoom(ServoQmlView* v, float zoom) {
  client().send(asView(v), Msg::SetZoom, pack(asView(v)->id, zoom));
}
void apiSetVisible(ServoQmlView* v, bool visible) {
  client().send(asView(v), Msg::SetVisible, pack(asView(v)->id, visible));
}
void apiSetFocused(ServoQmlView* v, bool focused) {
  client().send(asView(v), Msg::SetFocused, pack(asView(v)->id, focused));
}
void apiMouseMove(ServoQmlView* v, float x, float y) {
  client().send(asView(v), Msg::MouseMove, pack(asView(v)->id, x, y));
}
void apiMouseLeave(ServoQmlView* v) {
  client().send(asView(v), Msg::MouseLeave, pack(asView(v)->id));
}
void apiMouseButton(ServoQmlView* v, bool down, int button, float x, float y) {
  client().send(asView(v), Msg::MouseButton, pack(asView(v)->id, down, qint32(button), x, y));
}
void apiWheel(ServoQmlView* v, double dx, double dy, int mode, float x, float y) {
  client().send(asView(v), Msg::Wheel, pack(asView(v)->id, dx, dy, qint32(mode), x, y));
}
void apiKey(ServoQmlView* v, bool down, const char* key, const char* code, int location,
            uint32_t modifiers, bool repeat) {
  client().send(asView(v), Msg::Key,
                pack(asView(v)->id, down, QByteArray(key), QByteArray(code), qint32(location),
                     quint32(modifiers), repeat));
}
void apiEvaluate(ServoQmlView* v, const char* script, ServoQmlJsCallback done, void* user) {
  client().evaluate(asView(v), script, done, user);
}
qint64 apiProcessId() { return client().processId(); }
void apiCrashForTesting() { client().crashForTesting(); }

}  // namespace

const ServoApi* servoIpcApi() {
  static const ServoApi api{
      apiInit,      apiSpin,       apiShutdown,    apiRunning,     apiViewNew,
      apiViewFree,  apiLoad,       apiReload,      apiGoBack,      apiGoForward,
      apiResize,    apiSetScale,   apiSetZoom,     apiSetVisible,  apiSetFocused,
      apiMouseMove, apiMouseLeave, apiMouseButton, apiWheel,       apiKey,
      apiEvaluate,  apiProcessId,  apiCrashForTesting,
  };
  return &api;
}
