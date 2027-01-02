#pragma once

#include "Libs/Net/net_types.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVector>

/// Абстракция транспортного шлюза сессии чата.
/// Реализации: продакшн CollabNetworkGateway (TCP + E2E + TLS) и тестовый fake.
class IChatNetworkGateway : public QObject {
  Q_OBJECT
public:
  explicit IChatNetworkGateway(QObject* parent = nullptr) : QObject(parent) {}
  ~IChatNetworkGateway() override = default;

  virtual bool start(QString* error = nullptr) = 0;
  virtual void stop() = 0;
  virtual bool isRunning() const = 0;
  virtual bool connectToEndpoint(const QString& host, quint16 port,
    const QString& password, QString* error = nullptr) = 0;
  virtual bool send(const PeerId& peer, ChannelId channel,
    const QByteArray& payload, QString* error = nullptr) = 0;
  virtual void disconnectAll() = 0;
  virtual QVector<PeerSessionInfo> peers() const = 0;
  virtual bool isE2EEnabled() const = 0;

signals:
  void peerConnected(const PeerSessionInfo& session);
  void peerDisconnected(const PeerId& peer, DisconnectReason reason);
  void messageReceived(const PeerId& peer, ChannelId channel,
    const QByteArray& payload);
  void transportError(const QString& context, const QString& message);
};
