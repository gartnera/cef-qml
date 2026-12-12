#pragma once

#include <QByteArray>
#include <QObject>

#include <deque>
#include <vector>

class QSocketNotifier;

namespace servoipc {

// One end of a Unix stream socket carrying framed messages, optionally
// with a file descriptor each (SCM_RIGHTS). Used on the GUI thread of the
// plugin and the main thread of servo-qml-host.
//
// Frame: quint32 payload length, quint16 type, quint16 flags (bit 0: a
// file descriptor rides with the frame's first byte), payload.
//
// Writes never block: what the socket does not take is queued and written
// when it becomes writable.
class Channel : public QObject {
  Q_OBJECT

 public:
  struct Message {
    quint16 type = 0;
    QByteArray payload;
    int fd = -1;  // owned by whoever takes the message
  };

  // Takes ownership of `fd` (made non-blocking).
  explicit Channel(int fd, QObject* parent = nullptr);
  ~Channel() override;

  // Queues a message. `fd` (if >= 0) is duplicated; the caller keeps its own.
  void send(quint16 type, const QByteArray& payload = QByteArray(), int fd = -1);
  // Parsed messages received so far, oldest first.
  std::vector<Message> take();
  bool isOpen() const { return m_fd >= 0; }

  // Blocks until a message of `type` has arrived (it and the messages
  // before it stay queued for take()) or `timeoutMs` passed. False on
  // timeout or when the peer went away.
  bool waitFor(quint16 type, int timeoutMs);
  // Blocks until everything queued is written, or `timeoutMs` passed.
  bool flush(int timeoutMs);

 Q_SIGNALS:
  // New messages can be take()n.
  void messagesReady();
  // The peer closed the socket (or it failed). Messages already received
  // can still be taken.
  void disconnected();

 private:
  bool readSome();  // false on EOF/error
  void parse();
  bool writeSome();  // false on error
  void onReadable();
  void onWritable();
  void close();

  int m_fd = -1;
  QSocketNotifier* m_readNotifier = nullptr;
  QSocketNotifier* m_writeNotifier = nullptr;
  QByteArray m_in;
  std::deque<int> m_inFds;
  std::vector<Message> m_messages;
  QByteArray m_out;
  // Descriptors to attach at byte offsets of m_out (ascending).
  std::deque<std::pair<qsizetype, int>> m_outFds;
};

}  // namespace servoipc
