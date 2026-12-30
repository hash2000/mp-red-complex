#pragma once
#include "Libs/Net/i_peer_transport.h"
#include "Libs/Net/session/peer_connection.h"

#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QSslCertificate;

enum class TcpTlsMode { PlainTcp, TlsRequired };

/// Параметры TLS для TcpPeerTransport.
///
/// Режимы проверки сертификата сервера на клиенте:
/// - по умолчанию VerifyPeer: системные CA + caCertificateFiles, проверка имени хоста;
/// - если задан pinnedServerCertSha256 (32 байта raw SHA-256 или 64 hex-символа):
///   используется VerifyNone и отпечаток peerCertificate строго сверяется с pin
///   в момент encrypted — это позволяет работать с самоподписанным сервером без CA
///   и по LAN-IP вне SAN сертификата (sslErrors о SAN при VerifyNone игнорируются
///   только ради перехода к сверке pin, сам pin обязан совпасть строго),
///   при этом чужой сертификат (даже подписанный доверенным CA) отвергается;
/// - если allowInsecureDev == true и pin пуст: VerifyNone и ignoreSslErrors с
///   громким qWarning на каждое соединение (только для явного dev-режима).
///   На сервере allowInsecureDev переводит транспорт в PlainTcp.
struct TcpTlsOptions {
  TcpTlsMode mode = TcpTlsMode::PlainTcp;
  QStringList caCertificateFiles;           // клиентские доп. CA (PEM)
  QString serverCertificateFile;            // сервер PEM сертификат
  QString serverPrivateKeyFile;             // сервер PEM ключ
  QByteArray pinnedServerCertSha256;        // 32 байта raw SHA-256 DER или hex 64
  bool allowInsecureDev = false;            // только для явного dev: VerifyNone с громким qWarning

  static QByteArray certificateSha256Fingerprint(const QSslCertificate& cert);
};

class TcpPeerTransport final : public QObject, public IPeerTransport, public PeerConnectionHost {
  Q_OBJECT

public:
  explicit TcpPeerTransport(bool serverMode = false, QObject* parent = nullptr);
  ~TcpPeerTransport() override;

  void setServerMode(bool serverMode);      // до start()
  bool isServerMode() const;
  void setBindAddress(const QHostAddress& address); // default QHostAddress::Any
  QHostAddress bindAddress() const;
  void setTlsOptions(const TcpTlsOptions& options);
  const TcpTlsOptions& tlsOptions() const;
  bool isTlsActive() const;                 // запущен с TLS
  void setConnectTimeoutMs(int ms);         // default 5000

  bool connectToHost(const QString& host, quint16 port, const QString& roomPassword = {});
  bool connectToUrl(const QString& url, const QString& roomPassword = {}); // tcp://host:port, tls://host:port

  PeerInfo peerInfo() const;

  bool start(const TransportConfig& config) override;
  void stop() override;
  bool isRunning() const override;
  quint16 localPort() const override;
  PeerId localPeerId() const override;

  void setLanDiscoveryEnabled(bool enabled) override;
  QVector<PeerInfo> discoveredPeers() const override;

  bool connectTo(const PeerInfo& peer, const QString& roomPassword = {}) override;
  void disconnect(const PeerId& peer, DisconnectReason reason) override;
  QVector<PeerSessionInfo> peers() const override;

  IPeerChannel* channel(const PeerId& peer, ChannelId id) override;
  const IPeerChannel* channel(const PeerId& peer, ChannelId id) const override;

  void setListener(IPeerTransportListener* listener) override;
  TransportStats stats() const override;

  void onPeerConnected(PeerConnection& connection, const HandshakeMessage& remote) override;
  void onPeerDisconnected(PeerConnection& connection, DisconnectReason reason) override;
  void onConnectionMessage(PeerConnection& connection, ChannelId channel,
    const QByteArray& payload) override;
  void onConnectionError(PeerConnection& connection, const QString& error) override;

private:
  class Private;
  std::unique_ptr<Private> d;
};
