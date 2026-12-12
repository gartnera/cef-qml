// servo-qml-host: runs Servo (libservo_qml.so) for the ServoQml plugin in
// its own process. Started by the plugin with one end of a socket pair as
// fd 3 (--ipc-fd=3); speaks ipc/protocol.h over it and exits when the
// plugin goes away.

#include <QCoreApplication>
#include <QHash>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include <sys/mman.h>
#include <unistd.h>

#include "../ipc/channel.h"
#include "../ipc/protocol.h"
#include "servo_qml.h"

using servoipc::Channel;
using servoipc::Msg;
using servoipc::pack;
using servoipc::Reader;

namespace {

quint16 u16(Msg m) {
  return quint16(m);
}

QByteArray bytes(const char* s) {
  return s ? QByteArray(s) : QByteArray();
}

const char* cstr(const QByteArray& s) {
  return s.isNull() ? nullptr : s.constData();
}

class Host;

// One shared-memory frame buffer.
struct Buffer {
  int fd = -1;
  uchar* data = nullptr;
  size_t size = 0;
  quint32 width = 0;
  quint32 height = 0;
  bool fdSent = false;
  bool held = false;  // sent, not acknowledged yet

  void release() {
    if (data)
      ::munmap(data, size);
    if (fd >= 0)
      ::close(fd);
    *this = Buffer();
  }
  bool ensure(quint32 w, quint32 h) {
    if (data && width == w && height == h)
      return true;
    release();
    size = size_t(w) * size_t(h) * 4;
    if (size == 0)
      return false;
    fd = ::memfd_create("servo-qml-frame", MFD_CLOEXEC);
    if (fd < 0 || ::ftruncate(fd, off_t(size)) != 0) {
      release();
      return false;
    }
    void* p = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
      release();
      return false;
    }
    data = static_cast<uchar*>(p);
    width = w;
    height = h;
    return true;
  }
};

struct View {
  Host* host = nullptr;
  quint32 id = 0;
  ServoQmlView* servo = nullptr;
  Buffer buffers[2];
  // A frame that arrived while both buffers were held.
  QByteArray pending;
  quint32 pendingWidth = 0;
  quint32 pendingHeight = 0;

  ~View() {
    for (Buffer& b : buffers)
      b.release();
  }
};

struct Evaluation {
  Host* host;
  quint64 request;
};

class Host : public QObject {
 public:
  explicit Host(int fd) : m_channel(new Channel(fd, this)) {
    connect(m_channel, &Channel::messagesReady, this, &Host::onMessages);
    // The plugin is gone: nothing to save, leave at once (Servo's own
    // shutdown can take a while and nobody waits for it).
    connect(m_channel, &Channel::disconnected, this, [] { ::_exit(0); });
  }

  void send(Msg type, const QByteArray& payload) { m_channel->send(u16(type), payload); }

  void frame(View* v, const uint8_t* rgba, quint32 w, quint32 h);

 private:
  void onMessages();
  void handle(const Channel::Message& m);
  void sendFrame(View* v, const uint8_t* rgba, quint32 w, quint32 h);
  void spinSoon();

  static void wake(void* user) { static_cast<Host*>(user)->spinSoon(); }

  Channel* m_channel;
  QHash<quint32, View*> m_views;
  std::atomic<bool> m_spinPending{false};
  bool m_running = false;
};

Host* hostOf(void* user) {
  return static_cast<View*>(user)->host;
}

// --- Servo callbacks (inside servo_qml_spin or a view call) ---------------

void onFrame(void* user, const uint8_t* rgba, uint32_t w, uint32_t h) {
  auto* v = static_cast<View*>(user);
  v->host->frame(v, rgba, w, h);
}
void onUrl(void* user, const char* url) {
  hostOf(user)->send(Msg::UrlChanged, pack(static_cast<View*>(user)->id, bytes(url)));
}
void onTitle(void* user, const char* title) {
  hostOf(user)->send(Msg::TitleChanged, pack(static_cast<View*>(user)->id, bytes(title)));
}
void onStatusText(void* user, const char* text) {
  hostOf(user)->send(Msg::StatusText, pack(static_cast<View*>(user)->id, bytes(text)));
}
void onLoadStatus(void* user, int status) {
  hostOf(user)->send(Msg::LoadStatus, pack(static_cast<View*>(user)->id, qint32(status)));
}
void onHistory(void* user, bool back, bool forward) {
  hostOf(user)->send(Msg::History, pack(static_cast<View*>(user)->id, back, forward));
}
void onCursor(void* user, int cursor) {
  hostOf(user)->send(Msg::Cursor, pack(static_cast<View*>(user)->id, qint32(cursor)));
}
void onConsole(void* user, int level, const char* message) {
  hostOf(user)->send(Msg::Console,
                     pack(static_cast<View*>(user)->id, qint32(level), bytes(message)));
}
void onNewWindow(void* user, const char* url) {
  hostOf(user)->send(Msg::NewWindow, pack(static_cast<View*>(user)->id, bytes(url)));
}
void onCrashed(void* user, const char* reason) {
  hostOf(user)->send(Msg::Crashed, pack(static_cast<View*>(user)->id, bytes(reason)));
}

const ServoQmlViewCallbacks kCallbacks = {
    onFrame, onUrl,     onTitle,     onStatusText, onLoadStatus,
    onHistory, onCursor, onConsole, onNewWindow,  onCrashed,
};

void onEvaluated(void* user, const char* json, const char* error) {
  auto* e = static_cast<Evaluation*>(user);
  e->host->send(Msg::EvaluateResult, pack(e->request, bytes(json), bytes(error)));
  delete e;
}

// --- Host -----------------------------------------------------------------

void Host::spinSoon() {
  if (!m_spinPending.exchange(true))
    QMetaObject::invokeMethod(
        this,
        [this] {
          m_spinPending = false;
          if (m_running)
            servo_qml_spin();
        },
        Qt::QueuedConnection);
}

void Host::frame(View* v, const uint8_t* rgba, quint32 w, quint32 h) {
  for (int i = 0; i < 2; ++i) {
    if (!v->buffers[i].held) {
      sendFrame(v, rgba, w, h);
      return;
    }
  }
  // The plugin holds both: keep the newest until it gives one back.
  v->pending = QByteArray(reinterpret_cast<const char*>(rgba), qsizetype(w) * h * 4);
  v->pendingWidth = w;
  v->pendingHeight = h;
}

void Host::sendFrame(View* v, const uint8_t* rgba, quint32 w, quint32 h) {
  int index = v->buffers[0].held ? 1 : 0;
  Buffer& b = v->buffers[index];
  if (!b.ensure(w, h))
    return;
  std::memcpy(b.data, rgba, b.size);
  b.held = true;
  const QByteArray payload = pack(v->id, quint8(index), w, h);
  if (!b.fdSent) {
    m_channel->send(u16(Msg::Frame), payload, b.fd);
    b.fdSent = true;
  } else {
    m_channel->send(u16(Msg::Frame), payload);
  }
}

void Host::onMessages() {
  for (const Channel::Message& m : m_channel->take()) {
    handle(m);
    if (m.fd >= 0)
      ::close(m.fd);
  }
}

void Host::handle(const Channel::Message& m) {
  Reader in(m.payload);
  const Msg type = Msg(m.type);
  switch (type) {
    case Msg::Init: {
      QByteArray configDir, certs;
      in >> configDir >> certs;
      ServoQmlConfig config{};
      config.wake = &Host::wake;
      config.user = this;
      config.config_dir = cstr(configDir);
      config.certificate_path = cstr(certs);
      m_running = servo_qml_init(&config);
      send(Msg::InitDone, pack(m_running));
      if (!m_running) {
        m_channel->flush(5000);
        ::_exit(1);
      }
      return;
    }
    case Msg::Shutdown: {
      for (View* v : std::as_const(m_views)) {
        servo_qml_view_free(v->servo);
        delete v;
      }
      m_views.clear();
      if (m_running)
        servo_qml_shutdown();
      m_running = false;
      send(Msg::ShutdownDone, QByteArray());
      m_channel->flush(5000);
      ::_exit(0);
    }
    case Msg::CrashForTesting:
      if (qEnvironmentVariableIntValue("SERVO_QML_ALLOW_TEST_CRASH") == 1)
        std::abort();
      return;
    default:
      break;
  }

  quint32 id = 0;
  in >> id;
  if (type == Msg::ViewNew) {
    quint32 w = 0, h = 0;
    float scale = 1;
    QByteArray url;
    in >> w >> h >> scale >> url;
    auto* v = new View;
    v->host = this;
    v->id = id;
    m_views.insert(id, v);
    v->servo = m_running ? servo_qml_view_new(w, h, scale, cstr(url), &kCallbacks, v) : nullptr;
    if (!v->servo) {
      send(Msg::Crashed, pack(id, QByteArray("could not create a Servo view")));
      m_views.remove(id);
      delete v;
    }
    return;
  }
  View* v = m_views.value(id);
  if (!v)
    return;
  ServoQmlView* s = v->servo;
  switch (type) {
    case Msg::ViewFree:
      m_views.remove(id);
      servo_qml_view_free(s);
      delete v;
      spinSoon();
      break;
    case Msg::Load: {
      QByteArray url;
      in >> url;
      servo_qml_view_load(s, url.constData());
      break;
    }
    case Msg::Reload:
      servo_qml_view_reload(s);
      break;
    case Msg::GoBack:
      servo_qml_view_go_back(s);
      break;
    case Msg::GoForward:
      servo_qml_view_go_forward(s);
      break;
    case Msg::Resize: {
      quint32 w = 0, h = 0;
      in >> w >> h;
      servo_qml_view_resize(s, w, h);
      break;
    }
    case Msg::SetScale: {
      float f = 1;
      in >> f;
      servo_qml_view_set_scale(s, f);
      break;
    }
    case Msg::SetZoom: {
      float f = 1;
      in >> f;
      servo_qml_view_set_zoom(s, f);
      break;
    }
    case Msg::SetVisible: {
      bool b = true;
      in >> b;
      servo_qml_view_set_visible(s, b);
      break;
    }
    case Msg::SetFocused: {
      bool b = false;
      in >> b;
      servo_qml_view_set_focused(s, b);
      break;
    }
    case Msg::MouseMove: {
      float x = 0, y = 0;
      in >> x >> y;
      servo_qml_view_mouse_move(s, x, y);
      break;
    }
    case Msg::MouseLeave:
      servo_qml_view_mouse_leave(s);
      break;
    case Msg::MouseButton: {
      bool down = false;
      qint32 button = 0;
      float x = 0, y = 0;
      in >> down >> button >> x >> y;
      servo_qml_view_mouse_button(s, down, button, x, y);
      break;
    }
    case Msg::Wheel: {
      double dx = 0, dy = 0;
      qint32 mode = 0;
      float x = 0, y = 0;
      in >> dx >> dy >> mode >> x >> y;
      servo_qml_view_wheel(s, dx, dy, mode, x, y);
      break;
    }
    case Msg::Key: {
      bool down = false, repeat = false;
      QByteArray key, code;
      qint32 location = 0;
      quint32 modifiers = 0;
      in >> down >> key >> code >> location >> modifiers >> repeat;
      servo_qml_view_key(s, down, key.constData(), code.constData(), location, modifiers,
                         repeat);
      break;
    }
    case Msg::Evaluate: {
      quint64 request = 0;
      QByteArray script;
      in >> request >> script;
      servo_qml_view_evaluate_javascript(s, script.constData(), onEvaluated,
                                         new Evaluation{this, request});
      break;
    }
    case Msg::FrameAck: {
      quint8 index = 0;
      in >> index;
      if (index < 2)
        v->buffers[index].held = false;
      if (!v->pending.isEmpty()) {
        const QByteArray frame = std::exchange(v->pending, QByteArray());
        sendFrame(v, reinterpret_cast<const uint8_t*>(frame.constData()), v->pendingWidth,
                  v->pendingHeight);
      }
      break;
    }
    default:
      break;
  }
  // Input and navigation queue work in Servo: run it.
  spinSoon();
}

}  // namespace

int main(int argc, char** argv) {
  int fd = -1;
  for (int i = 1; i < argc; ++i)
    if (std::strncmp(argv[i], "--ipc-fd=", 9) == 0)
      fd = std::atoi(argv[i] + 9);
  if (fd < 0) {
    std::fprintf(stderr, "servo-qml-host: started by the ServoQml plugin only (--ipc-fd=N)\n");
    return 2;
  }
  QCoreApplication app(argc, argv);
  Host host(fd);
  return app.exec();
}
