#pragma once
#include "Libs/Net/link/i_peer_link.h"
#include "Libs/Net/protocol/handshake_frame.h"

#include <QObject>

#include <memory>

class QTcpSocket;

/// Линк над потоковым QTcpSocket (или QSslSocket). Сокет принадлежит линку
/// и удаляется вместе с ним (или позже через отложенное удаление владельца).
/// Линк передаёт в IPeerLinkReceiver::onLinkData поток байт без интерпретации
/// границ сообщений — разбор кадров выполняет PeerConnection.
class TcpPeerLink final : public QObject, public IPeerLink {
public:
  /// Максимальный размер передаваемого в send блока байт (кадр протокола).
  static constexpr qsizetype kMaxFrameBytes = HandshakeFrameCodec::kMaxBodySize - 4;
  /// Верхний предел очереди записи сокета до срабатывания backpressure.
  static constexpr qint64 kMaxPendingWriteBytes = 8 * 1024 * 1024;
  /// Верхний предел входных байт, накопленных до установки получателя.
  static constexpr qint64 kMaxInboundBufferBytes = 8 * 1024 * 1024;
  /// Ограничение внутреннего буфера чтения сокета Qt.
  static constexpr qint64 kSocketReadBufferBytes = 4 * 1024 * 1024;

  explicit TcpPeerLink(QTcpSocket* socket);
  explicit TcpPeerLink(std::unique_ptr<QTcpSocket> socket);
  ~TcpPeerLink() override;

  void setReceiver(IPeerLinkReceiver* receiver) override;
  SendStatus send(const QByteArray& data,
    Reliability reliability = Reliability::ReliableOrdered) override;
  void close() override;
  bool isOpen() const override;
  qint64 pendingBytes() const override;
  std::optional<QPair<QHostAddress, quint16>> remoteEndpoint() const override;

  QTcpSocket* socket() const;
  /// Прочитать байты, уже поступившие в сокет до подключения readyRead.
  void readAvailableNow();

private:
  void handleReadyRead();
  void handleTransportClosed();
  void closeInternal(bool abortNow);
  void notifyClosed();

  std::unique_ptr<QTcpSocket> _socket;
  IPeerLinkReceiver* _receiver = nullptr;
  QByteArray _preReceiverBuffer;
  bool _closed = false;
  bool _closedNotified = false;
};
