#include "channel.h"

#include <QDeadlineTimer>
#include <QSocketNotifier>
#include <QtEndian>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <utility>

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace servoipc {

namespace {
constexpr qsizetype kHeader = 8;
constexpr int kMaxFdsPerRead = 16;
}  // namespace

Channel::Channel(int fd, QObject* parent) : QObject(parent), m_fd(fd) {
  ::fcntl(m_fd, F_SETFL, ::fcntl(m_fd, F_GETFL) | O_NONBLOCK);
  m_readNotifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
  connect(m_readNotifier, &QSocketNotifier::activated, this, &Channel::onReadable);
  m_writeNotifier = new QSocketNotifier(m_fd, QSocketNotifier::Write, this);
  m_writeNotifier->setEnabled(false);
  connect(m_writeNotifier, &QSocketNotifier::activated, this, &Channel::onWritable);
}

Channel::~Channel() {
  close();
  for (const Message& m : m_messages)
    if (m.fd >= 0)
      ::close(m.fd);
}

void Channel::close() {
  if (m_fd < 0)
    return;
  delete m_readNotifier;
  delete m_writeNotifier;
  m_readNotifier = m_writeNotifier = nullptr;
  ::close(m_fd);
  m_fd = -1;
  for (int fd : m_inFds)
    ::close(fd);
  m_inFds.clear();
  for (const auto& [offset, fd] : m_outFds)
    ::close(fd);
  m_outFds.clear();
  m_out.clear();
}

void Channel::send(quint16 type, const QByteArray& payload, int fd) {
  if (m_fd < 0) {
    return;
  }
  char header[kHeader];
  qToLittleEndian<quint32>(quint32(payload.size()), header);
  qToLittleEndian<quint16>(type, header + 4);
  qToLittleEndian<quint16>(fd >= 0 ? 1 : 0, header + 6);
  if (fd >= 0) {
    const int dup = ::fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (dup >= 0)
      m_outFds.emplace_back(m_out.size(), dup);
    else
      qToLittleEndian<quint16>(0, header + 6);
  }
  m_out.append(header, kHeader);
  m_out.append(payload);
  if (!writeSome()) {
    close();
    QMetaObject::invokeMethod(this, &Channel::disconnected, Qt::QueuedConnection);
  }
}

bool Channel::writeSome() {
  while (!m_out.isEmpty()) {
    const bool attach = !m_outFds.empty() && m_outFds.front().first == 0;
    // Stop before the next descriptor's frame, so it starts a sendmsg.
    qsizetype end = m_out.size();
    for (const auto& [offset, fd] : m_outFds) {
      if (offset > 0) {
        end = offset;
        break;
      }
    }
    iovec iov{m_out.data(), size_t(end)};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))];
    if (attach) {
      msg.msg_control = control;
      msg.msg_controllen = sizeof(control);
      cmsghdr* c = CMSG_FIRSTHDR(&msg);
      c->cmsg_level = SOL_SOCKET;
      c->cmsg_type = SCM_RIGHTS;
      c->cmsg_len = CMSG_LEN(sizeof(int));
      std::memcpy(CMSG_DATA(c), &m_outFds.front().second, sizeof(int));
    }
    const ssize_t n = ::sendmsg(m_fd, &msg, MSG_NOSIGNAL);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        if (m_writeNotifier)
          m_writeNotifier->setEnabled(true);
        return true;
      }
      return false;
    }
    if (attach) {
      ::close(m_outFds.front().second);
      m_outFds.pop_front();
    }
    m_out.remove(0, n);
    for (auto& entry : m_outFds)
      entry.first -= n;
  }
  if (m_writeNotifier)
    m_writeNotifier->setEnabled(false);
  return true;
}

bool Channel::readSome() {
  char buffer[65536];
  iovec iov{buffer, sizeof(buffer)};
  alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int) * kMaxFdsPerRead)];
  msghdr msg{};
  msg.msg_iov = &iov;
  msg.msg_iovlen = 1;
  msg.msg_control = control;
  msg.msg_controllen = sizeof(control);
  ssize_t n;
  do {
    n = ::recvmsg(m_fd, &msg, MSG_CMSG_CLOEXEC);
  } while (n < 0 && errno == EINTR);
  if (n < 0)
    return errno == EAGAIN || errno == EWOULDBLOCK;
  for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
    if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS)
      continue;
    const size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
    for (size_t i = 0; i < count; ++i) {
      int fd;
      std::memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof(int));
      m_inFds.push_back(fd);
    }
  }
  if (n == 0)
    return false;  // EOF
  m_in.append(buffer, n);
  return true;
}

void Channel::parse() {
  qsizetype pos = 0;
  while (m_in.size() - pos >= kHeader) {
    const char* h = m_in.constData() + pos;
    const quint32 length = qFromLittleEndian<quint32>(h);
    if (m_in.size() - pos - kHeader < qsizetype(length))
      break;
    Message m;
    m.type = qFromLittleEndian<quint16>(h + 4);
    const quint16 flags = qFromLittleEndian<quint16>(h + 6);
    m.payload = m_in.mid(pos + kHeader, length);
    if ((flags & 1) && !m_inFds.empty()) {
      m.fd = m_inFds.front();
      m_inFds.pop_front();
    }
    m_messages.push_back(std::move(m));
    pos += kHeader + length;
  }
  if (pos)
    m_in.remove(0, pos);
}

std::vector<Channel::Message> Channel::take() {
  return std::exchange(m_messages, {});
}

void Channel::onReadable() {
  const size_t before = m_messages.size();
  bool open = true;
  // Drain what is there now; more wakes the notifier again.
  for (int i = 0; i < 64 && open; ++i) {
    const qsizetype had = m_in.size();
    const size_t fds = m_inFds.size();
    open = readSome();
    if (m_in.size() == had && m_inFds.size() == fds)
      break;  // EAGAIN
  }
  parse();
  if (m_messages.size() != before)
    Q_EMIT messagesReady();
  if (!open) {
    close();
    Q_EMIT disconnected();
  }
}

void Channel::onWritable() {
  if (!writeSome()) {
    close();
    Q_EMIT disconnected();
  }
}

bool Channel::waitFor(quint16 type, int timeoutMs) {
  QDeadlineTimer deadline(timeoutMs);
  for (;;) {
    for (const Message& m : m_messages)
      if (m.type == type)
        return true;
    if (m_fd < 0 || deadline.hasExpired())
      return false;
    pollfd p{m_fd, short(POLLIN | (m_out.isEmpty() ? 0 : POLLOUT)), 0};
    const int r = ::poll(&p, 1, int(std::max<qint64>(0, deadline.remainingTime())));
    if (r < 0 && errno != EINTR)
      return false;
    if (r <= 0)
      continue;
    if ((p.revents & POLLOUT) && !writeSome()) {
      close();
      QMetaObject::invokeMethod(this, &Channel::disconnected, Qt::QueuedConnection);
      return false;
    }
    if (p.revents & (POLLIN | POLLHUP | POLLERR)) {
      const bool open = readSome();
      parse();
      if (!open) {
        close();
        QMetaObject::invokeMethod(this, &Channel::disconnected, Qt::QueuedConnection);
        // Messages before the EOF may still hold `type`.
        for (const Message& m : m_messages)
          if (m.type == type)
            return true;
        return false;
      }
    }
  }
}

bool Channel::flush(int timeoutMs) {
  QDeadlineTimer deadline(timeoutMs);
  while (m_fd >= 0 && !m_out.isEmpty()) {
    if (deadline.hasExpired())
      return false;
    pollfd p{m_fd, POLLOUT, 0};
    const int r = ::poll(&p, 1, int(std::max<qint64>(0, deadline.remainingTime())));
    if (r < 0 && errno != EINTR)
      return false;
    if (r > 0 && !writeSome())
      return false;
  }
  return m_out.isEmpty();
}

}  // namespace servoipc
