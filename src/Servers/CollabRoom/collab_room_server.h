#pragma once

#include "Libs/Collab/room/collab_room_core.h"
#include "Libs/Net/i_peer_transport.h"

#include <QObject>
#include <QStringList>

#include <functional>
#include <memory>

/// Headless-сервер комнат: GnsPeerTransport + CollabE2ESession +
/// CollabRoomCore + SQLCipher-хранилище. Не использует Qt Widgets и профиль.
class CollabRoomServer : public QObject {
  Q_OBJECT

public:
  struct Options {
    QString name = QStringLiteral("CollabRoom");
    quint16 port = 0;
    bool discovery = false;
    bool upnp = false;
    int maxPeers = 64;
    int maxParticipants = 128;
    QString dataDir;
    QString keyFile;
    QString dbKeyFile;
    QString dbKeyHex;
    QString configFile;
    QString importFile;
    QString roomPasswordFile;
    /// Транспорт: "gns" (по умолчанию) или "tcp".
    QString transport = QStringLiteral("gns");
    /// Адрес привязки для TCP (пусто — QHostAddress::Any).
    QString bindAddress;
    QString tlsCertFile;
    QString tlsKeyFile;
    /// Только для локальной разработки: разрешить TCP без TLS.
    bool insecureDev = false;
  };

  using TransportFactory = std::function<std::unique_ptr<IPeerTransport>()>;

  explicit CollabRoomServer(const Options& options, QObject* parent = nullptr);
  ~CollabRoomServer() override;

  /// Подмена фабрики транспорта для тестов и внешней композиции (до start()).
  void setTransportFactory(TransportFactory factory);
  bool start(QString* error = nullptr);
  void stop();
  bool isRunning() const;
  quint16 localPort() const;
  QByteArray localPeerIdHex() const;

  QString execCommand(const QString& commandLine, QString* reply = nullptr);
  QString statusJson() const;

signals:
  void quitRequested();

private:
  struct Private;
  std::unique_ptr<Private> d;
};
