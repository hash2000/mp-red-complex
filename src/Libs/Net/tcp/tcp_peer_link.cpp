#include "Libs/Net/tcp/tcp_peer_link.h"

#include <QAbstractSocket>
#include <QDebug>
#include <QHostAddress>
#include <QTcpSocket>

#include <utility>

TcpPeerLink::TcpPeerLink(QTcpSocket* socket)
  : TcpPeerLink(std::unique_ptr<QTcpSocket>(socket)) {
}

TcpPeerLink::TcpPeerLink(std::unique_ptr<QTcpSocket> socket)
  : QObject(nullptr)
  , _socket(std::move(socket)) {
  if (_socket) {
    _socket->setParent(nullptr);
    _socket->setReadBufferSize(kSocketReadBufferBytes);

    connect(_socket.get(), &QTcpSocket::readyRead, this, [this] {
      handleReadyRead();
    });
    connect(_socket.get(), &QTcpSocket::disconnected, this, [this] {
      handleTransportClosed();
    });
    connect(_socket.get(), &QAbstractSocket::errorOccurred, this,
      [this](QAbstractSocket::SocketError) {
        handleTransportClosed();
      });

    if (_socket->state() != QAbstractSocket::ConnectedState) {
      _closed = true;
    }
  }
  else {
    _closed = true;
  }
}

TcpPeerLink::~TcpPeerLink() {
  _receiver = nullptr;
  if (_socket) {
    disconnect(_socket.get(), nullptr, this, nullptr);
    if (_socket->state() != QAbstractSocket::UnconnectedState) {
      _socket->abort();
    }
    _socket.reset();
  }
}

void TcpPeerLink::setReceiver(IPeerLinkReceiver* receiver) {
  _receiver = receiver;
  if (_receiver && !_closed && !_preReceiverBuffer.isEmpty()) {
    QByteArray pending = std::move(_preReceiverBuffer);
    _preReceiverBuffer.clear();
    _receiver->onLinkData(pending);
  }
}

SendStatus TcpPeerLink::send(const QByteArray& data, Reliability reliability) {
  // TCP — надёжный поток, признак надёжности отдельного кадра здесь не нужен.
  Q_UNUSED(reliability);
  if (_closed || !_socket || _socket->state() != QAbstractSocket::ConnectedState) {
    return _closed ? SendStatus::ChannelClosed : SendStatus::PeerGone;
  }

  if (data.size() > kMaxFrameBytes) {
    return SendStatus::TooLarge;
  }

  if (_socket->bytesToWrite() > kMaxPendingWriteBytes
      || _socket->bytesToWrite() + data.size() > kMaxPendingWriteBytes) {
    qWarning("TCP-линк: переполнена очередь записи, соединение закрыто.");
    closeInternal(true);
    return SendStatus::Backpressure;
  }

  const qint64 written = _socket->write(data);
  _socket->flush();
  if (written < 0
      || _socket->state() == QAbstractSocket::UnconnectedState
      || _socket->state() == QAbstractSocket::ClosingState) {
    handleTransportClosed();
    return SendStatus::PeerGone;
  }
  return SendStatus::Ok;
}

void TcpPeerLink::close() {
  closeInternal(false);
}

bool TcpPeerLink::isOpen() const {
  return !_closed && _socket
    && _socket->state() == QAbstractSocket::ConnectedState;
}

qint64 TcpPeerLink::pendingBytes() const {
  return _socket ? _socket->bytesToWrite() : 0;
}

std::optional<QPair<QHostAddress, quint16>> TcpPeerLink::remoteEndpoint() const {
  if (!_socket || _socket->peerAddress().isNull()) {
    return std::nullopt;
  }
  return qMakePair(_socket->peerAddress(), _socket->peerPort());
}

QTcpSocket* TcpPeerLink::socket() const {
  return _socket.get();
}

void TcpPeerLink::readAvailableNow() {
  if (!_closed && _socket && _socket->bytesAvailable() > 0) {
    handleReadyRead();
  }
}

void TcpPeerLink::handleReadyRead() {
  if (_closed || !_socket) {
    return;
  }

  const QByteArray data = _socket->readAll();
  if (data.isEmpty()) {
    return;
  }

  if (_receiver) {
    _receiver->onLinkData(data);
    return;
  }

  _preReceiverBuffer.append(data);
  if (_preReceiverBuffer.size() > kMaxInboundBufferBytes) {
    qWarning("TCP-линк: превышен лимит входного буфера до установки получателя.");
    closeInternal(true);
  }
}

void TcpPeerLink::handleTransportClosed() {
  if (_closed) {
    notifyClosed();
    return;
  }

  _closed = true;
  _preReceiverBuffer.clear();
  if (_socket) {
    disconnect(_socket.get(), nullptr, this, nullptr);
  }
  notifyClosed();
}

void TcpPeerLink::closeInternal(bool abortNow) {
  if (_closed) {
    notifyClosed();
    return;
  }

  _closed = true;
  _preReceiverBuffer.clear();
  if (_socket) {
    disconnect(_socket.get(), nullptr, this, nullptr);
    if (abortNow) {
      _socket->abort();
    }
    else if (_socket->state() != QAbstractSocket::UnconnectedState) {
      // Штатное закрытие отдаёт уже поставленные в очередь байты (включая Bye).
      _socket->disconnectFromHost();
    }
  }
  notifyClosed();
}

void TcpPeerLink::notifyClosed() {
  if (_closedNotified) {
    return;
  }
  _closedNotified = true;

  IPeerLinkReceiver* target = _receiver;
  if (target) {
    target->onLinkClosed();
  }
}
