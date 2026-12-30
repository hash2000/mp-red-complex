#include "Libs/Net/tcp/tcp_peer_transport.h"

#include "Libs/Identity/identity.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/tcp/tcp_peer_link.h"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QDebug>
#include <QFile>
#include <QHostAddress>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace {

constexpr int kMaxPendingUnauthenticatedSockets = 64;

class TcpListenerServer final : public QTcpServer {
public:
  std::function<void(qintptr)> onIncoming;

  explicit TcpListenerServer(QObject* parent = nullptr)
    : QTcpServer(parent) {
  }

protected:
  void incomingConnection(qintptr socketDescriptor) override {
    if (onIncoming) {
      onIncoming(socketDescriptor);
    }
  }
};

QVector<ChannelSpec> defaultTcpChannels() {
  return {
    { 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
    { 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
    { 2, QStringLiteral("assets"), Reliability::Reliable, 64 * 1024 },
    { 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
  };
}

bool constantTimeEquals(const QByteArray& left, const QByteArray& right) {
  if (left.size() != right.size() || left.isEmpty()) {
    return false;
  }
  unsigned char difference = 0;
  for (qsizetype i = 0; i < left.size(); ++i) {
    difference |= static_cast<unsigned char>(left.at(i) ^ right.at(i));
  }
  return difference == 0;
}

QByteArray normalizedSha256Pin(const QByteArray& value) {
  if (value.size() == 32) {
    return value;
  }
  const QByteArray trimmed = value.trimmed();
  if (trimmed.size() == 64) {
    bool ok = true;
    for (const char c : trimmed) {
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
            || (c >= 'A' && c <= 'F'))) {
        ok = false;
        break;
      }
    }
    if (ok) {
      const QByteArray decoded = QByteArray::fromHex(trimmed);
      if (decoded.size() == 32) {
        return decoded;
      }
    }
  }
  return {};
}

QSslKey loadServerPrivateKey(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  const QByteArray pem = file.readAll();
  QSslKey key(pem, QSsl::Rsa, QSsl::Pem, QSsl::PrivateKey);
  if (key.isNull()) {
    key = QSslKey(pem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey);
  }
  return key;
}

bool sameTargetHost(const QString& left, const QString& right) {
  QString a = left.trimmed();
  QString b = right.trimmed();
  if (a.startsWith(QLatin1Char('[')) && a.endsWith(QLatin1Char(']'))) {
    a = a.mid(1, a.size() - 2);
  }
  if (b.startsWith(QLatin1Char('[')) && b.endsWith(QLatin1Char(']'))) {
    b = b.mid(1, b.size() - 2);
  }
  return a.compare(b, Qt::CaseInsensitive) == 0;
}

} // namespace

QByteArray TcpTlsOptions::certificateSha256Fingerprint(const QSslCertificate& cert) {
  if (cert.isNull()) {
    return {};
  }
  const QByteArray der = cert.toDer();
  if (der.isEmpty()) {
    return {};
  }
  return QCryptographicHash::hash(der, QCryptographicHash::Sha256);
}

class TcpPeerTransport::Private {
public:
  struct PendingSocket {
    std::unique_ptr<QTcpSocket> socket;
    std::unique_ptr<QTimer> timer;
    QString host;
    quint16 port = 0;
    QByteArray roomPassword;
    QByteArray pin;
    TcpTlsMode mode = TcpTlsMode::PlainTcp;
    bool outgoing = false;
    bool handled = false;
    bool insecureWarned = false;
  };

  TcpPeerTransport* q = nullptr;
  TransportConfig config;
  bool serverMode = false;
  QHostAddress bindAddress = QHostAddress::Any;
  TcpTlsOptions tls;
  int connectTimeoutMs = 5000;
  bool running = false;
  bool stopping = false;
  bool tlsActive = false;
  bool lanDiscovery = false;
  PeerId localId;
  IPeerTransportListener* listener = nullptr;

  std::unique_ptr<TcpListenerServer> server;
  QSslConfiguration serverSslConfig;
  QList<QSslCertificate> serverCertChain;
  QSslKey serverPrivateKey;

  QHash<QTcpSocket*, std::shared_ptr<PendingSocket>> pending;
  QHash<PeerConnection*, std::shared_ptr<PeerConnection>> instances;
  QHash<PeerId, std::shared_ptr<PeerConnection>> sessions;

  bool clientTargetValid = false;
  QString clientTargetHost;
  quint16 clientTargetPort = 0;

  explicit Private(TcpPeerTransport* owner)
    : q(owner) {
  }

  TcpTlsMode effectiveMode() const {
    // В dev-режиме сервер явно работает в PlainTcp.
    if (serverMode && tls.allowInsecureDev) {
      return TcpTlsMode::PlainTcp;
    }
    return tls.mode == TcpTlsMode::TlsRequired
      ? TcpTlsMode::TlsRequired : TcpTlsMode::PlainTcp;
  }

  void reportError(const QString& context, const QString& message) {
    qWarning() << "TcpPeerTransport:" << context << message;
    if (!stopping && listener) {
      listener->onTransportError(context, message);
    }
  }

  void schedulePendingErase(QTcpSocket* key) {
    QTimer::singleShot(0, q, [this, key] {
      pending.remove(key);
    });
  }

  void failPendingSocket(QTcpSocket* key, const QString& reason, bool report) {
    auto it = pending.find(key);
    if (it == pending.end()) {
      return;
    }
    auto entry = it.value();
    if (entry->handled) {
      schedulePendingErase(key);
      return;
    }

    entry->handled = true;
    if (entry->timer) {
      entry->timer->stop();
    }
    if (entry->socket) {
      QObject::disconnect(entry->socket.get(), nullptr, q, nullptr);
      entry->socket->abort();
    }
    schedulePendingErase(key);

    if (report && !stopping) {
      reportError(QStringLiteral("tcp-connect"), reason);
    }
  }

  QString endpointLabelFor(QTcpSocket* socket) const {
    auto it = pending.constFind(socket);
    if (it != pending.constEnd() && it.value()) {
      return QStringLiteral("%1:%2").arg(it.value()->host).arg(it.value()->port);
    }
    return socket ? socket->peerAddress().toString() : QString();
  }

  void loadCustomCaCertificates(QSslConfiguration* conf) const {
    if (!conf || tls.caCertificateFiles.isEmpty()) {
      return;
    }
    QList<QSslCertificate> custom;
    for (const QString& file : tls.caCertificateFiles) {
      const auto certs = QSslCertificate::fromPath(file, QSsl::Pem);
      for (const auto& cert : certs) {
        if (!cert.isNull()) {
          custom.append(cert);
        }
      }
    }
    if (!custom.isEmpty()) {
      conf->setCaCertificates(conf->caCertificates() + custom);
    }
  }

  bool openOutgoingSocket(const QString& host, quint16 port,
      const QString& roomPassword, TcpTlsMode mode) {
    std::unique_ptr<QTcpSocket> socket;
    if (mode == TcpTlsMode::TlsRequired) {
      socket = std::make_unique<QSslSocket>();
    }
    else {
      socket = std::make_unique<QTcpSocket>();
    }

    QTcpSocket* raw = socket.get();
    raw->setReadBufferSize(TcpPeerLink::kSocketReadBufferBytes);

    auto entry = std::make_shared<PendingSocket>();
    entry->socket = std::move(socket);
    entry->host = host;
    entry->port = port;
    entry->mode = mode;
    entry->outgoing = true;
    entry->roomPassword = roomPassword.isEmpty()
      ? config.roomPassword : roomPassword.toUtf8();

    if (!tls.pinnedServerCertSha256.isEmpty()) {
      entry->pin = normalizedSha256Pin(tls.pinnedServerCertSha256);
      if (entry->pin.isEmpty()) {
        reportError(QStringLiteral("tls-config"),
          QStringLiteral("Некорректный pinnedServerCertSha256 (ожидаются 32 байта или 64 hex)."));
        return false;
      }
    }

    QSslSocket* ssl = mode == TcpTlsMode::TlsRequired
      ? qobject_cast<QSslSocket*>(raw) : nullptr;
    if (ssl) {
      QSslConfiguration conf = QSslConfiguration::defaultConfiguration();
      loadCustomCaCertificates(&conf);
      // VerifyNone при непустом pin компенсируется строгой проверкой отпечатка
      // в обработчике encrypted: самоподписанный сервер без CA доступен по pin,
      // а сертификат с чужим pin отклоняется даже при доверенном CA.
      if (!entry->pin.isEmpty() || tls.allowInsecureDev) {
        conf.setPeerVerifyMode(QSslSocket::VerifyNone);
      }
      else {
        conf.setPeerVerifyMode(QSslSocket::VerifyPeer);
      }
      ssl->setSslConfiguration(conf);
    }

    if (ssl) {
      connect(ssl, &QSslSocket::encrypted, q, [this, raw] {
        onPendingEncrypted(raw);
      });
      connect(ssl, &QSslSocket::sslErrors, q,
        [this, raw](const QList<QSslError>& errors) {
          onPendingSslErrors(raw, errors);
        });
    }
    else {
      connect(raw, &QTcpSocket::connected, q, [this, raw] {
        onPendingPlainConnected(raw);
      });
    }

    connect(raw, &QTcpSocket::disconnected, q, [this, raw] {
      onPendingClosed(raw);
    });
    connect(raw, &QAbstractSocket::errorOccurred, q,
      [this, raw](QAbstractSocket::SocketError) {
        onPendingClosed(raw);
      });

    entry->timer = std::make_unique<QTimer>();
    entry->timer->setSingleShot(true);
    connect(entry->timer.get(), &QTimer::timeout, q, [this, raw, host, port] {
      auto it = pending.constFind(raw);
      if (it == pending.constEnd() || !it.value() || it.value()->handled || stopping) {
        return;
      }
      failPendingSocket(raw,
        QStringLiteral("Таймаут подключения к %1:%2 за %3 мс: сервер не ответил. Проверьте маршрут, адрес (из эмулятора Android хост — 10.0.2.2), firewall и что порт — TCP комнаты, а не UDP/STUN/GNS.")
          .arg(host).arg(port).arg(connectTimeoutMs),
        true);
    });
    const int timeout = connectTimeoutMs > 0 ? connectTimeoutMs : 5000;
    entry->timer->start(timeout);

    pending.insert(raw, entry);

    if (ssl) {
      ssl->connectToHostEncrypted(host, port);
    }
    else {
      raw->connectToHost(host, port);
    }
    return true;
  }

  void onPendingPlainConnected(QTcpSocket* key) {
    auto it = pending.constFind(key);
    if (it == pending.constEnd() || !it.value() || it.value()->handled || stopping) {
      return;
    }
    promotePending(key);
  }

  void onPendingEncrypted(QTcpSocket* key) {
    auto it = pending.find(key);
    if (it == pending.end() || !it.value() || it.value()->handled || stopping) {
      return;
    }
    auto entry = it.value();
    if (!entry->pin.isEmpty()) {
      auto* ssl = qobject_cast<QSslSocket*>(entry->socket.get());
      const QSslCertificate cert = ssl ? ssl->peerCertificate() : QSslCertificate();
      const QByteArray actual = TcpTlsOptions::certificateSha256Fingerprint(cert);
      if (!constantTimeEquals(actual, entry->pin)) {
        const QString expectedHex = QString::fromLatin1(entry->pin.toHex());
        const QString actualHex = QString::fromLatin1(actual.toHex());
        qWarning() << "TcpPeerTransport: отпечаток сертификата сервера не совпадает с pin. Ожидался" << expectedHex << "получен" << actualHex;
        failPendingSocket(key,
          QStringLiteral("Отпечаток сертификата сервера не совпадает с pin. Ожидался SHA-256 %1, получен %2.")
            .arg(expectedHex, actualHex),
          true);
        return;
      }
    }
    promotePending(key);
  }

  void onPendingSslErrors(QTcpSocket* key, const QList<QSslError>& errors) {
    auto it = pending.find(key);
    if (it == pending.end() || !it.value() || it.value()->handled || stopping) {
      return;
    }
    auto entry = it.value();
    if (entry->mode != TcpTlsMode::TlsRequired) {
      return;
    }

    auto* ssl = qobject_cast<QSslSocket*>(entry->socket.get());
    if (!ssl) {
      failPendingSocket(key, QStringLiteral("Ошибка TLS-сокета."), true);
      return;
    }

    if (!entry->pin.isEmpty()) {
      // Fingerprint pinning: решение о доверии принимает строгая сверка SHA-256
      // сертификата в onPendingEncrypted после сигнала encrypted. Qt/OpenSSL при
      // VerifyNone всё равно может прислать sslErrors (например, IP клиента не
      // входит в SAN сертификата) — обрывать handshake здесь нельзя, иначе pin
      // работает только для SAN localhost/127.0.0.1. Чужой сертификат с другим
      // отпечатком будет отклонён в onPendingEncrypted после завершения TLS.
      ssl->ignoreSslErrors(errors);
      return;
    }

    if (tls.allowInsecureDev) {
      if (!entry->insecureWarned) {
        entry->insecureWarned = true;
        qWarning() << "ВНИМАНИЕ: небезопасный режим TLS (allowInsecureDev): ошибки сертификата игнорируются, проверка подлинности сервера отключена!";
      }
      ssl->ignoreSslErrors(errors);
      return;
    }

    QStringList details;
    for (const auto& error : errors) {
      if (details.size() >= 3) {
        break;
      }
      details.append(error.errorString());
    }
    failPendingSocket(key,
      QStringLiteral("Проверка сертификата TLS не пройдена (%1: %2). При самоподписанном сертификате используйте режим pin отпечатка SHA-256 или укажите CA PEM; проверьте также, что IP/домен сервера входит в SAN сертификата.")
        .arg(endpointLabelFor(key), details.join(QStringLiteral("; "))), true);
  }

  void onPendingClosed(QTcpSocket* key) {
    if (stopping) {
      return;
    }
    auto it = pending.constFind(key);
    if (it == pending.constEnd() || !it.value() || it.value()->handled) {
      return;
    }
    auto entry = it.value();
    const QAbstractSocket::SocketError code = key->error();
    const QString socketError = key->errorString();
    const QString endpoint = QStringLiteral("%1:%2").arg(entry->host).arg(entry->port);

    QString reason;
    if (code == QAbstractSocket::UnknownSocketError) {
      reason = QStringLiteral("Сервер %1 закрыл TCP-соединение до завершения handshake. Проверьте, что на этом порту работает сервер TCP-комнаты (--transport tcp), а не GNS или несовместимый порт.")
        .arg(endpoint);
    }
    else {
      reason = QStringLiteral("Ошибка TCP-сокета при подключении к %1 (код %2: %3).")
        .arg(endpoint).arg(static_cast<int>(code)).arg(socketError);
      if (code == QAbstractSocket::ConnectionRefusedError) {
        reason += QStringLiteral(" Сервер отклонил TCP-подключение: проверьте, что сервер комнат запущен (CollabRoom --transport tcp или «Сеть» → «Сервер комнат» в Launcher), указаны верный адрес и порт сервера, а порт разрешён в firewall. Порт GNS/STUN не подходит для TCP-чата.");
      }
      else if (code == QAbstractSocket::HostNotFoundError) {
        reason += QStringLiteral(" DNS-имя сервера не разрешено — проверьте адрес хоста.");
      }
      else if (entry->mode == TcpTlsMode::TlsRequired) {
        reason += QStringLiteral(" Проверьте TLS-режим порта сервера (для --insecure-dev на сервере у клиента выбирайте Plain TCP).");
      }
    }
    failPendingSocket(key, reason, true);
  }

  void promotePending(QTcpSocket* key) {
    auto it = pending.find(key);
    if (it == pending.end() || !it.value() || it.value()->handled || stopping) {
      return;
    }
    auto entry = it.value();
    entry->handled = true;
    if (entry->timer) {
      entry->timer->stop();
    }

    QTcpSocket* raw = entry->socket.get();
    if (!raw || raw->state() != QAbstractSocket::ConnectedState) {
      if (raw) {
        QObject::disconnect(raw, nullptr, q, nullptr);
        raw->abort();
      }
      pending.erase(it);
      QTimer::singleShot(0, q, [entry] {
        Q_UNUSED(entry);
      });
      return;
    }

    // Отсоединяем служебные сигналы ожидания до передачи сокета в TcpPeerLink.
    QObject::disconnect(raw, nullptr, q, nullptr);
    std::unique_ptr<QTcpSocket> ownedSocket = std::move(entry->socket);
    const bool initiator = entry->outgoing;
    const QByteArray roomPassword = entry->roomPassword;
    pending.erase(it);

    createSession(std::move(ownedSocket), initiator, roomPassword);
  }

  void createSession(std::unique_ptr<QTcpSocket> socket, bool initiator,
      const QByteArray& roomPassword) {
    if (!socket || stopping || !running) {
      return;
    }

    TransportConfig sessionConfig = config;
    sessionConfig.role = initiator ? PeerRole::Guest : PeerRole::Host;
    if (initiator) {
      sessionConfig.roomPassword = roomPassword;
    }

    auto link = std::make_unique<TcpPeerLink>(std::move(socket));
    TcpPeerLink* rawLink = link.get();
    auto connection = std::make_shared<PeerConnection>(sessionConfig, q, nullptr);
    connection->setLink(std::move(link));
    instances.insert(connection.get(), connection);

    if (initiator) {
      connection->startInitiator();
    }
    else {
      connection->startResponder();
    }

    if (connection->link() == rawLink) {
      rawLink->readAvailableNow();
    }
  }

  void onIncomingSocket(qintptr descriptor) {
    if (!running || stopping || !server) {
      return;
    }

    const bool tooManyPending = pending.size() >= kMaxPendingUnauthenticatedSockets;
    const bool maxPeersReached = config.maxPeers > 0
      && static_cast<quint32>(instances.size() + pending.size()) >= config.maxPeers;
    if (tooManyPending || maxPeersReached) {
      qWarning() << "TcpPeerTransport: входящее соединение отклонено (лимит пиров или ожидающих рукопожатий).";
      QTcpSocket rejected;
      if (rejected.setSocketDescriptor(descriptor)) {
        rejected.abort();
      }
      return;
    }

    const TcpTlsMode mode = effectiveMode();
    std::unique_ptr<QTcpSocket> socket;
    if (mode == TcpTlsMode::TlsRequired) {
      socket = std::make_unique<QSslSocket>();
    }
    else {
      socket = std::make_unique<QTcpSocket>();
    }

    QTcpSocket* raw = socket.get();
    raw->setReadBufferSize(TcpPeerLink::kSocketReadBufferBytes);
    if (!raw->setSocketDescriptor(descriptor)) {
      qWarning() << "TcpPeerTransport: не удалось принять дескриптор сокета.";
      return;
    }

    auto entry = std::make_shared<PendingSocket>();
    entry->socket = std::move(socket);
    entry->port = raw->peerPort();
    entry->roomPassword = config.roomPassword;
    entry->mode = mode;
    entry->outgoing = false;

    connect(raw, &QTcpSocket::disconnected, q, [this, raw] {
      onIncomingPendingClosed(raw);
    });
    connect(raw, &QAbstractSocket::errorOccurred, q,
      [this, raw](QAbstractSocket::SocketError) {
        onIncomingPendingClosed(raw);
      });

    entry->timer = std::make_unique<QTimer>();
    entry->timer->setSingleShot(true);
    connect(entry->timer.get(), &QTimer::timeout, q, [this, raw] {
      auto it = pending.constFind(raw);
      if (it == pending.constEnd() || !it.value() || it.value()->handled || stopping) {
        return;
      }
      failPendingSocket(raw,
        QStringLiteral("Таймаут рукопожатия входящего соединения."), false);
    });
    entry->timer->start(config.handshakeTimeoutMs > 0 ? config.handshakeTimeoutMs : 5000);
    pending.insert(raw, entry);

    if (mode == TcpTlsMode::TlsRequired) {
      auto* ssl = qobject_cast<QSslSocket*>(raw);
      if (!ssl) {
        failPendingSocket(raw, QStringLiteral("Внутренняя ошибка TLS-сокета."), true);
        return;
      }
      ssl->setSslConfiguration(serverSslConfig);
      ssl->setLocalCertificateChain(serverCertChain);
      ssl->setLocalCertificate(serverCertChain.first());
      ssl->setPrivateKey(serverPrivateKey);
      connect(ssl, &QSslSocket::encrypted, q, [this, raw] {
        onPendingEncrypted(raw);
      });
      ssl->startServerEncryption();
      return;
    }

    promotePending(raw);
  }

  void onIncomingPendingClosed(QTcpSocket* key) {
    if (stopping) {
      return;
    }
    auto it = pending.find(key);
    if (it == pending.end() || !it.value() || it.value()->handled) {
      return;
    }
    // Неаутентифицированное входящее соединение ушло — тихо убираем, без
    // ложных уведомлений об отключении пира и без отчёта о неверном peerId.
    it.value()->handled = true;
    if (it.value()->timer) {
      it.value()->timer->stop();
    }
    if (it.value()->socket) {
      QObject::disconnect(it.value()->socket.get(), nullptr, q, nullptr);
    }
    schedulePendingErase(key);
  }

  bool connectToHostInternal(const QString& host, quint16 port,
      const QString& roomPassword, TcpTlsMode mode) {
    if (!running || stopping || host.trimmed().isEmpty() || port == 0) {
      return false;
    }

    if (mode == TcpTlsMode::TlsRequired
        && !tls.pinnedServerCertSha256.isEmpty()
        && normalizedSha256Pin(tls.pinnedServerCertSha256).isEmpty()) {
      reportError(QStringLiteral("tls-config"),
        QStringLiteral("Некорректный формат pinnedServerCertSha256."));
      return false;
    }

    bool outgoingPending = false;
    for (const auto& entry : pending) {
      if (entry && entry->outgoing && !entry->handled) {
        outgoingPending = true;
        break;
      }
    }
    const bool hasSessions = !sessions.isEmpty();

    if ((outgoingPending || hasSessions) && clientTargetValid
        && clientTargetPort == port && sameTargetHost(clientTargetHost, host)) {
      return true;
    }

    if (outgoingPending || hasSessions) {
      // Смена цели или повторное подключение к другому адресу: одна активная
      // исходящая сессия клиента. Прежние сокеты закрываем до запуска новой.
      QVector<QTcpSocket*> pendingKeys;
      for (auto it = pending.constBegin(); it != pending.constEnd(); ++it) {
        if (it.value() && it.value()->outgoing && !it.value()->handled) {
          pendingKeys.append(it.key());
        }
      }
      for (QTcpSocket* key : pendingKeys) {
        failPendingSocket(key, QString(), false);
      }

      QVector<std::shared_ptr<PeerConnection>> oldConnections;
      for (const auto& connection : sessions) {
        if (connection) {
          oldConnections.append(connection);
        }
      }
      for (const auto& connection : oldConnections) {
        connection->disconnect(DisconnectReason::LocalRequest);
      }
    }

    clientTargetValid = true;
    clientTargetHost = host;
    clientTargetPort = port;
    return openOutgoingSocket(host, port, roomPassword, mode);
  }

  void stop() {
    if (stopping) {
      return;
    }
    stopping = true;
    running = false;
    tlsActive = false;
    clientTargetValid = false;

    if (server) {
      server->close();
      server.reset();
    }

    QVector<std::shared_ptr<PeerConnection>> retiredInstances;
    retiredInstances.reserve(instances.size());
    for (const auto& connection : instances) {
      if (connection) {
        retiredInstances.append(connection);
      }
    }
    for (const auto& connection : retiredInstances) {
      connection->disconnect(DisconnectReason::LocalRequest);
    }
    sessions.clear();
    instances.clear();

    auto retiredPending = pending;
    pending.clear();
    for (auto it = retiredPending.begin(); it != retiredPending.end(); ++it) {
      auto& entry = it.value();
      if (!entry) {
        continue;
      }
      entry->handled = true;
      if (entry->timer) {
        entry->timer->stop();
      }
      if (entry->socket) {
        QObject::disconnect(entry->socket.get(), nullptr, q, nullptr);
        entry->socket->abort();
      }
    }

    if (!retiredInstances.isEmpty() || !retiredPending.isEmpty()) {
      // Освобождаем shared_ptr объектов вне стека их собственных сигналов.
      QTimer::singleShot(0, q, [retiredInstances, retiredPending] {
        Q_UNUSED(retiredInstances);
        Q_UNUSED(retiredPending);
      });
    }

    stopping = false;
  }
};

TcpPeerTransport::TcpPeerTransport(bool serverMode, QObject* parent)
  : QObject(parent)
  , d(std::make_unique<Private>(this)) {
  d->serverMode = serverMode;
}

TcpPeerTransport::~TcpPeerTransport() {
  d->stop();
}

void TcpPeerTransport::setServerMode(bool serverMode) {
  if (d->running) {
    qWarning() << "TcpPeerTransport: setServerMode вызван на запущенном транспорте — игнорируется.";
    return;
  }
  d->serverMode = serverMode;
}

bool TcpPeerTransport::isServerMode() const {
  return d->serverMode;
}

void TcpPeerTransport::setBindAddress(const QHostAddress& address) {
  d->bindAddress = address;
}

QHostAddress TcpPeerTransport::bindAddress() const {
  return d->bindAddress;
}

void TcpPeerTransport::setTlsOptions(const TcpTlsOptions& options) {
  d->tls = options;
  if (!d->running || !d->serverMode) {
    d->tlsActive = d->running && d->effectiveMode() == TcpTlsMode::TlsRequired;
  }
}

const TcpTlsOptions& TcpPeerTransport::tlsOptions() const {
  return d->tls;
}

bool TcpPeerTransport::isTlsActive() const {
  return d->running && d->tlsActive;
}

void TcpPeerTransport::setConnectTimeoutMs(int ms) {
  d->connectTimeoutMs = ms > 0 ? ms : 5000;
}

bool TcpPeerTransport::connectToHost(const QString& host, quint16 port,
    const QString& roomPassword) {
  return d->connectToHostInternal(host, port, roomPassword, d->effectiveMode());
}

bool TcpPeerTransport::connectToUrl(const QString& url, const QString& roomPassword) {
  const QString trimmed = url.trimmed();
  TcpTlsMode mode = d->tls.mode;
  QString host;
  int port = -1;

  if (trimmed.contains(QStringLiteral("://"))) {
    const QUrl parsed(trimmed);
    const QString scheme = parsed.scheme().toLower();
    if (scheme == QLatin1String("tls") || scheme == QLatin1String("tcps")) {
      mode = TcpTlsMode::TlsRequired;
      d->tls.mode = TcpTlsMode::TlsRequired;
      if (!d->serverMode) {
        d->tlsActive = d->running && d->effectiveMode() == TcpTlsMode::TlsRequired;
      }
    }
    else if (scheme == QLatin1String("tcp")) {
      mode = TcpTlsMode::PlainTcp;
    }
    else {
      return false;
    }
    host = parsed.host();
    port = parsed.port(-1);
  }
  else {
    const int colon = trimmed.lastIndexOf(QLatin1Char(':'));
    if (colon <= 0) {
      return false;
    }
    host = trimmed.left(colon);
    bool ok = false;
    const int parsedPort = trimmed.mid(colon + 1).toInt(&ok);
    if (!ok) {
      return false;
    }
    port = parsedPort;
  }

  if (port <= 0 || port > 65535) {
    return false;
  }
  return d->connectToHostInternal(host, static_cast<quint16>(port), roomPassword, mode);
}

PeerInfo TcpPeerTransport::peerInfo() const {
  PeerInfo info;
  info.id = localPeerId();
  info.displayName = d->config.displayName;
  if (d->bindAddress.isNull()
      || d->bindAddress.protocol() == QAbstractSocket::AnyIPProtocol) {
    info.address = QHostAddress::LocalHost;
  }
  else {
    info.address = d->bindAddress;
  }
  info.port = localPort();
  info.appId = d->config.appId;
  info.version = d->config.appVersion;
  return info;
}

bool TcpPeerTransport::start(const TransportConfig& newConfig) {
  if (d->running) {
    return true;
  }

  if (newConfig.appId.trimmed().isEmpty()) {
    d->reportError(QStringLiteral("tcp-start"), QStringLiteral("Не задан appId."));
    qWarning() << "TcpPeerTransport: отказ в start — пустой appId.";
    return false;
  }
  if (newConfig.identity.signPublicKey.isEmpty()) {
    d->reportError(QStringLiteral("tcp-start"), QStringLiteral("Не задана карточка идентичности (signPublicKey)."));
    qWarning() << "TcpPeerTransport: отказ в start — пустой signPublicKey.";
    return false;
  }
  if (!newConfig.signTranscript) {
    d->reportError(QStringLiteral("tcp-start"), QStringLiteral("Не задана функция подписи транскрипта (signTranscript)."));
    qWarning() << "TcpPeerTransport: отказ в start — пустой signTranscript.";
    return false;
  }

  d->config = newConfig;
  if (d->config.channels.isEmpty()) {
    d->config.channels = defaultTcpChannels();
  }
  d->localId = Identity::peerId(d->config.identity.signPublicKey).toLatin1();
  if (d->localId.isEmpty()) {
    return false;
  }

  if (d->tls.allowInsecureDev) {
    qWarning() << "ВНИМАНИЕ: небезопасный режим TCP/TLS (allowInsecureDev) включён явно — проверка сертификатов отключена или TLS не используется!";
  }

  const TcpTlsMode mode = d->effectiveMode();
  d->tlsActive = mode == TcpTlsMode::TlsRequired;

  if (d->serverMode && mode == TcpTlsMode::TlsRequired) {
    d->serverCertChain = QSslCertificate::fromPath(d->tls.serverCertificateFile, QSsl::Pem);
    if (d->serverCertChain.isEmpty() || d->serverCertChain.first().isNull()) {
      d->reportError(QStringLiteral("tls-server"),
        QStringLiteral("Не удалось загрузить серверный сертификат PEM."));
      qWarning() << "TcpPeerTransport: неверный или пустой serverCertificateFile.";
      return false;
    }
    d->serverPrivateKey = loadServerPrivateKey(d->tls.serverPrivateKeyFile);
    if (d->serverPrivateKey.isNull()) {
      d->reportError(QStringLiteral("tls-server"),
        QStringLiteral("Не удалось загрузить приватный ключ сервера PEM."));
      qWarning() << "TcpPeerTransport: неверный или пустой serverPrivateKeyFile.";
      d->serverCertChain.clear();
      return false;
    }

    d->serverSslConfig = QSslConfiguration::defaultConfiguration();
    d->serverSslConfig.setLocalCertificateChain(d->serverCertChain);
    d->serverSslConfig.setLocalCertificate(d->serverCertChain.first());
    d->serverSslConfig.setPrivateKey(d->serverPrivateKey);
    // Аутентификация клиента выполняется на уровне карточки Ed25519 в Hello.
    d->serverSslConfig.setPeerVerifyMode(QSslSocket::VerifyNone);
  }

  if (d->serverMode) {
    d->server = std::make_unique<TcpListenerServer>();
    d->server->setMaxPendingConnections(64);
    d->server->onIncoming = [this](qintptr descriptor) {
      d->onIncomingSocket(descriptor);
    };
    connect(d->server.get(), &QTcpServer::acceptError, this,
      [this](QAbstractSocket::SocketError) {
        if (!d->stopping) {
          d->reportError(QStringLiteral("tcp-listen"),
            d->server ? d->server->errorString() : QStringLiteral("Ошибка принятия соединения."));
        }
      });

    if (!d->server->listen(d->bindAddress, d->config.listenPort)) {
      const QString message = d->server->errorString();
      d->server.reset();
      d->tlsActive = false;
      d->reportError(QStringLiteral("tcp-listen"), message);
      qWarning() << "TcpPeerTransport: listen() не удался:" << message;
      return false;
    }
    qInfo() << "TcpPeerTransport: сервер слушает TCP"
      << d->server->serverAddress().toString() << "порт" << d->server->serverPort()
      << "TLS:" << (d->effectiveMode() == TcpTlsMode::TlsRequired
        ? QStringLiteral("да") : QStringLiteral("НЕТ (plain)"));
  }

  d->running = true;
  return true;
}

void TcpPeerTransport::stop() {
  d->stop();
}

bool TcpPeerTransport::isRunning() const {
  return d->running;
}

quint16 TcpPeerTransport::localPort() const {
  if (!d->running || !d->serverMode || !d->server) {
    return 0;
  }
  return d->server->serverPort();
}

PeerId TcpPeerTransport::localPeerId() const {
  return d->localId;
}

void TcpPeerTransport::setLanDiscoveryEnabled(bool enabled) {
  d->lanDiscovery = enabled;
}

QVector<PeerInfo> TcpPeerTransport::discoveredPeers() const {
  return {};
}

bool TcpPeerTransport::connectTo(const PeerInfo& peer, const QString& roomPassword) {
  if (d->serverMode || !d->running || peer.port == 0 || peer.address.isNull()) {
    return false;
  }
  if (!peer.id.isEmpty() && peer.id == d->localId) {
    return false;
  }
  return connectToHost(peer.address.toString(), peer.port, roomPassword);
}

void TcpPeerTransport::disconnect(const PeerId& peer, DisconnectReason reason) {
  auto it = d->sessions.find(peer);
  if (it == d->sessions.end()) {
    const PeerId normalized = normalizePeerId(peer);
    if (!normalized.isEmpty()) {
      it = d->sessions.find(normalized);
    }
  }
  if (it != d->sessions.end() && it.value()) {
    std::shared_ptr<PeerConnection> target = it.value();
    target->disconnect(reason);
  }
}

QVector<PeerSessionInfo> TcpPeerTransport::peers() const {
  QVector<PeerSessionInfo> result;
  for (const auto& connection : d->sessions) {
    if (connection && connection->isConnected()) {
      result.append(connection->session());
    }
  }
  std::sort(result.begin(), result.end(), [](const PeerSessionInfo& a, const PeerSessionInfo& b) {
    return a.id < b.id;
  });
  return result;
}

IPeerChannel* TcpPeerTransport::channel(const PeerId& peer, ChannelId id) {
  auto it = d->sessions.constFind(peer);
  if (it == d->sessions.constEnd()) {
    const PeerId normalized = normalizePeerId(peer);
    if (!normalized.isEmpty()) {
      it = d->sessions.constFind(normalized);
    }
  }
  return (it == d->sessions.constEnd() || !it.value())
    ? nullptr : it.value()->channel(id);
}

const IPeerChannel* TcpPeerTransport::channel(const PeerId& peer, ChannelId id) const {
  auto it = d->sessions.constFind(peer);
  if (it == d->sessions.constEnd()) {
    const PeerId normalized = normalizePeerId(peer);
    if (!normalized.isEmpty()) {
      it = d->sessions.constFind(normalized);
    }
  }
  return (it == d->sessions.constEnd() || !it.value())
    ? nullptr : it.value()->channel(id);
}

void TcpPeerTransport::setListener(IPeerTransportListener* listener) {
  d->listener = listener;
}

TransportStats TcpPeerTransport::stats() const {
  TransportStats result;
  for (const auto& connection : d->instances) {
    if (!connection) {
      continue;
    }
    const TransportStats stats = connection->stats();
    result.bytesSent += stats.bytesSent;
    result.bytesReceived += stats.bytesReceived;
    result.messagesSent += stats.messagesSent;
    result.messagesReceived += stats.messagesReceived;
    result.messagesDropped += stats.messagesDropped;
    result.peers += stats.peers;
  }
  return result;
}

void TcpPeerTransport::onPeerConnected(PeerConnection& connection,
    const HandshakeMessage& remote) {
  Q_UNUSED(remote);
  if (d->stopping || !d->running) {
    connection.disconnect(DisconnectReason::LocalRequest);
    return;
  }

  const auto instanceIt = d->instances.find(&connection);
  if (instanceIt == d->instances.end()) {
    connection.disconnect(DisconnectReason::LocalRequest);
    return;
  }

  const PeerId peerId = connection.peerId();
  if (peerId.isEmpty()) {
    connection.disconnect(DisconnectReason::ProtocolError);
    return;
  }

  if (!d->serverMode) {
    // На клиенте одновременно поддерживается только одна активная сессия.
    QVector<QPair<PeerId, std::shared_ptr<PeerConnection>>> others;
    for (auto it = d->sessions.constBegin(); it != d->sessions.constEnd(); ++it) {
      if (it.value().get() != &connection) {
        others.append(qMakePair(it.key(), it.value()));
      }
    }
    for (const auto& pair : others) {
      d->sessions.remove(pair.first);
      pair.second->disconnect(DisconnectReason::LocalRequest);
    }
  }

  const bool alreadyRegistered = d->sessions.contains(peerId);
  if (!alreadyRegistered && d->config.maxPeers > 0
      && static_cast<quint32>(d->sessions.size()) >= d->config.maxPeers) {
    qWarning() << "TcpPeerTransport: превышен maxPeers при рукопожатии, пир отклонён.";
    connection.disconnect(DisconnectReason::LocalRequest);
    return;
  }

  // Сначала атомарно заменяем запись в sessions, затем закрываем старый экземпляр:
  // его синхронный/отложенный onPeerDisconnected уже не найдёт себя в sessions.
  std::shared_ptr<PeerConnection> replaced;
  auto existing = d->sessions.find(peerId);
  if (existing != d->sessions.end() && existing.value().get() != &connection) {
    replaced = existing.value();
    d->sessions.erase(existing);
  }
  d->sessions.insert(peerId, instanceIt.value());

  if (replaced) {
    replaced->disconnect(DisconnectReason::RemoteRequest);
  }

  const PeerSessionInfo session = connection.session();
  if (d->listener && !d->stopping) {
    d->listener->onPeerConnected(session);
    for (const auto& spec : connection.negotiatedChannels()) {
      if (d->stopping || d->sessions.value(peerId, nullptr).get() != &connection) {
        break;
      }
      if (d->listener) {
        d->listener->onChannelOpened(session.id, spec);
      }
    }
  }
}

void TcpPeerTransport::onPeerDisconnected(PeerConnection& connection,
    DisconnectReason reason) {
  if (d->stopping) {
    return;
  }

  bool wasRegistered = false;
  PeerId registeredId;
  for (auto it = d->sessions.begin(); it != d->sessions.end();) {
    if (it.value().get() == &connection) {
      wasRegistered = true;
      registeredId = it.key();
      it = d->sessions.erase(it);
      break;
    }
    ++it;
  }

  std::shared_ptr<PeerConnection> retired;
  auto instanceIt = d->instances.find(&connection);
  if (instanceIt != d->instances.end()) {
    retired = instanceIt.value();
    d->instances.erase(instanceIt);
  }
  if (retired) {
    QTimer::singleShot(0, this, [retired] {
      Q_UNUSED(retired);
    });
  }

  if (wasRegistered && d->listener && !d->stopping) {
    d->listener->onPeerDisconnected(registeredId, reason);
  }
  else if (!wasRegistered && connection.isInitiator() && !d->stopping
      && (reason == DisconnectReason::HandshakeFailed
        || reason == DisconnectReason::Timeout
        || reason == DisconnectReason::ProtocolError
        || reason == DisconnectReason::TransportError)) {
    // Неустановленный пир не порождает onPeerDisconnected наружу, но причину
    // обрыва исходящего рукопожатия передаём как диагностическую ошибку.
    d->reportError(QStringLiteral("tcp-handshake"),
      QStringLiteral("Исходящее рукопожатие/соединение завершено с кодом причины %1.")
        .arg(static_cast<int>(reason)));
  }
}

void TcpPeerTransport::onConnectionMessage(PeerConnection& connection,
    ChannelId channel, const QByteArray& payload) {
  if (d->stopping || !d->listener) {
    return;
  }
  const PeerId peer = connection.peerId();
  auto it = d->sessions.constFind(peer);
  if (it == d->sessions.constEnd() || it.value().get() != &connection) {
    // Пакеты от вытесненной сессии или незавершившей рукопожатие игнорируются.
    return;
  }
  d->listener->onMessage(peer, channel, payload);
}

void TcpPeerTransport::onConnectionError(PeerConnection& connection,
    const QString& error) {
  if (d->stopping || !d->listener) {
    return;
  }
  const PeerId id = connection.peerId();
  const QString context = id.isEmpty()
    ? QStringLiteral("tcp-handshake")
    : QStringLiteral("tcp %1").arg(QString::fromLatin1(id));
  d->listener->onTransportError(context, error);
}
