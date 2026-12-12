#pragma once

// Wire protocol between ServoQml (the QML plugin, "client") and
// servo-qml-host (the process running Servo, "host"), over a Unix stream
// socket. See IpcChannel for the framing.
//
// Payloads are QDataStream-serialized (version kStreamVersion) in the order
// given in each comment. Strings are UTF-8 QByteArrays; a null QByteArray
// stands for a C NULL. View ids are chosen by the client.
//
// Frames travel through shared memory: each view has two memfd buffers in
// the host, sent to the client (as the message's file descriptor) when
// they are created or resized. The host writes a frame into a buffer the
// client does not hold, sends Frame, and reuses that buffer once the client
// answers FrameAck.

#include <QDataStream>
#include <QIODevice>
#include <QtGlobal>

namespace servoipc {

constexpr int kStreamVersion = QDataStream::Qt_6_0;

enum class Msg : quint16 {
  // client -> host
  Init = 1,      // QByteArray configDir, QByteArray certificatePath
  Shutdown,      //
  ViewNew,       // quint32 view, quint32 w, quint32 h, float scale, QByteArray url
  ViewFree,      // quint32 view
  Load,          // quint32 view, QByteArray url
  Reload,        // quint32 view
  GoBack,        // quint32 view
  GoForward,     // quint32 view
  Resize,        // quint32 view, quint32 w, quint32 h
  SetScale,      // quint32 view, float scale
  SetZoom,       // quint32 view, float zoom
  SetVisible,    // quint32 view, bool
  SetFocused,    // quint32 view, bool
  MouseMove,     // quint32 view, float x, float y
  MouseLeave,    // quint32 view
  MouseButton,   // quint32 view, bool down, qint32 button, float x, float y
  Wheel,         // quint32 view, double dx, double dy, qint32 mode, float x, float y
  Key,           // quint32 view, bool down, QByteArray key, QByteArray code,
                 // qint32 location, quint32 modifiers, bool repeat
  Evaluate,      // quint32 view, quint64 request, QByteArray script
  FrameAck,      // quint32 view, quint8 buffer
  CrashForTesting,  // (host aborts; only with SERVO_QML_ALLOW_TEST_CRASH=1)

  // host -> client
  InitDone = 100,  // bool ok
  ShutdownDone,    //
  Frame,           // quint32 view, quint8 buffer, quint32 w, quint32 h
                   // [+ fd: the buffer's new memfd, w*h*4 bytes]
  UrlChanged,      // quint32 view, QByteArray url
  TitleChanged,    // quint32 view, QByteArray title
  StatusText,      // quint32 view, QByteArray text
  LoadStatus,      // quint32 view, qint32 status
  History,         // quint32 view, bool canGoBack, bool canGoForward
  Cursor,          // quint32 view, qint32 cursor
  Console,         // quint32 view, qint32 level, QByteArray message
  NewWindow,       // quint32 view, QByteArray url
  Crashed,         // quint32 view, QByteArray reason
  EvaluateResult,  // quint64 request, QByteArray json, QByteArray error
};

// Writes `args` into a payload.
template <typename... Args>
QByteArray pack(const Args&... args) {
  QByteArray out;
  QDataStream s(&out, QIODevice::WriteOnly);
  s.setVersion(kStreamVersion);
  s.setFloatingPointPrecision(QDataStream::SinglePrecision);
  (void)(s << ... << args);
  return out;
}

// Reads a payload written by pack(). Both use single precision for float
// and double alike (the stream's floating point precision).
class Reader {
 public:
  explicit Reader(const QByteArray& payload) : m_stream(payload) {
    m_stream.setVersion(kStreamVersion);
    m_stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
  }
  template <typename T>
  Reader& operator>>(T& value) {
    m_stream >> value;
    return *this;
  }
  bool ok() const { return m_stream.status() == QDataStream::Ok; }

 private:
  QDataStream m_stream;
};

}  // namespace servoipc
