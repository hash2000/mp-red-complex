#pragma once

#include "Content/ChatClientModule/session/chat_client_types.h"
#include "Content/ChatClientModule/session/chat_network_gateway.h"

#include <memory>

/// Продакшн-шлюз чата поверх CollabNetworkService и TcpPeerTransport (клиент, TLS, E2E).
/// На каждый запуск start() CollabNetworkService создаёт свежий TcpPeerTransport
/// (serverMode=false, localPort=0) с сохранёнными параметрами TLS и таймаутом.
class CollabNetworkGateway final : public IChatNetworkGateway {
  Q_OBJECT
public:
  CollabNetworkGateway(const ChatClientIdentity& identity,
    const ChatClientConfig& config, QObject* parent = nullptr);
  ~CollabNetworkGateway() override;

  static std::unique_ptr<CollabNetworkGateway> create(
    const ChatClientIdentity& identity, const ChatClientConfig& config,
    QObject* parent = nullptr);

  bool start(QString* error = nullptr) override;
  void stop() override;
  bool isRunning() const override;
  bool connectToEndpoint(const QString& host, quint16 port,
    const QString& password, QString* error = nullptr) override;
  bool send(const PeerId& peer, ChannelId channel,
    const QByteArray& payload, QString* error = nullptr) override;
  void disconnectAll() override;
  QVector<PeerSessionInfo> peers() const override;
  bool isE2EEnabled() const override;

private:
  class Private;
  std::unique_ptr<Private> d;
};
