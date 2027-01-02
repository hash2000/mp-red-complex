#include "collab_network_gateway.h"

#include "Libs/Collab/collab_channels.h"
#include "Libs/Collab/e2e/collab_e2e.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"

#include <QHostAddress>
#include <QStringList>

#include <memory>
#include <utility>

namespace {

QString normalizeHostLiteral(const QString& raw) {
  QString host = raw.trimmed();
  if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']'))
      && host.size() > 2) {
    host = host.mid(1, host.size() - 2);
  }
  return host;
}

} // namespace

class CollabNetworkGateway::Private {
public:
  std::shared_ptr<CommandContext> context;
  std::unique_ptr<CollabNetworkService> network;
  std::shared_ptr<ICollabCrypto> crypto;
  TransportConfig transportTemplate;
  CollabNetworkService::TransportFactory transportFactory;
  QString roomPassword;
  QString displayName;

  CollabNetworkGateway* q = nullptr;

  Private(const ChatClientIdentity& identity, const ChatClientConfig& config,
    CollabNetworkGateway* gatewayOwner)
    : q(gatewayOwner) {
    roomPassword = config.roomPassword;

    displayName = identity.displayName.trimmed();
    if (displayName.isEmpty()) {
      displayName = identity.keys.userHash.left(12);
    }
    const IdentityCard card = Identity::createCard(identity.keys, displayName);

    transportTemplate.appId = QByteArrayLiteral("redcomplex.tools");
    transportTemplate.displayName = displayName;
    transportTemplate.role = PeerRole::Guest;
    transportTemplate.listenPort = 0;
    transportTemplate.lanDiscovery = false;
    transportTemplate.discoveryAnnounce = false;
    transportTemplate.roomPassword = config.roomPassword.toUtf8();
    transportTemplate.channels = CollabDefaults::defaultChannelSpecs();
    transportTemplate.features = CollabDefaults::defaultCollabFeatures();
    transportTemplate.identity = card;
    auto signKeys = std::make_shared<IdentityKeys>(identity.keys);
    transportTemplate.signTranscript = [signKeys](const QByteArray& transcript) {
      return Identity::sign(*signKeys, transcript);
    };
    transportTemplate.maxPeers = 16;
    transportTemplate.handshakeTimeoutMs = qMax(1000, config.handshakeTimeoutMs);
    transportTemplate.enableP2P = false;

    const TcpTlsOptions tlsOptions = config.tlsOptions;
    const int connectTimeoutMs = qMax(100, config.connectTimeoutMs);
    transportFactory = [tlsOptions, connectTimeoutMs]() -> std::unique_ptr<IPeerTransport> {
      auto transport = std::make_unique<TcpPeerTransport>(false);
      transport->setTlsOptions(tlsOptions);
      transport->setConnectTimeoutMs(connectTimeoutMs);
      return transport;
    };

    crypto = std::make_shared<IdentityCollabCrypto>(identity.keys);
    context = std::make_shared<CommandContext>(nullptr, nullptr,
      QStringLiteral("chat.client"), nullptr);
  }

  // Каждая сетевая сессия поднимается на свежем CollabNetworkService: свежий
  // CollabE2ESession (без старых epoch/групповых ключей и счётчиков replay) и
  // новый TcpPeerTransport с теми же TLS-параметрами.
  CollabNetworkService* ensureNetwork() {
    if (network) {
      return network.get();
    }
    // context объявлен выше network: network разрушается первым и его лямбды
    // не обращаются к уже разрушенному context.
    auto* qPtr = q;
    network = std::make_unique<CollabNetworkService>(context,
      transportFactory,
      [this](TransportConfig& out, QString* error) -> bool {
        Q_UNUSED(error);
        out = transportTemplate;
        return true;
      }, crypto, nullptr);
    network->setRoomPassword(roomPassword);

    QObject::connect(network.get(), &CollabNetworkService::peerConnected, qPtr,
      [qPtr](const PeerSessionInfo& session) { emit qPtr->peerConnected(session); });
    QObject::connect(network.get(), &CollabNetworkService::peerDisconnected, qPtr,
      [qPtr](const PeerId& peer, DisconnectReason reason) {
        emit qPtr->peerDisconnected(peer, reason);
      });
    QObject::connect(network.get(), &CollabNetworkService::messageReceived, qPtr,
      [qPtr](const PeerId& peer, ChannelId channel, const QByteArray& payload) {
        emit qPtr->messageReceived(peer, channel, payload);
      });
    QObject::connect(network.get(), &CollabNetworkService::errorOccurred, qPtr,
      [qPtr](const QString& message) {
        emit qPtr->transportError(QStringLiteral("connect"), message);
      });
    QObject::connect(network.get(), &CollabNetworkService::transportError, qPtr,
      [qPtr](const QString& contextName, const QString& message) {
        emit qPtr->transportError(contextName, message);
      });
    return network.get();
  }

  void destroyNetwork() {
    if (!network) {
      return;
    }
    if (network->isRunning() || network->isNetworkEnabled()) {
      network->setEnabled(false, nullptr);
    }
    network.reset();
  }

};

CollabNetworkGateway::CollabNetworkGateway(const ChatClientIdentity& identity,
  const ChatClientConfig& config, QObject* parent)
  : IChatNetworkGateway(parent)
  , d(std::make_unique<Private>(identity, config, this)) {
}

CollabNetworkGateway::~CollabNetworkGateway() {
  d->destroyNetwork();
}

std::unique_ptr<CollabNetworkGateway> CollabNetworkGateway::create(
  const ChatClientIdentity& identity, const ChatClientConfig& config,
  QObject* parent) {
  return std::make_unique<CollabNetworkGateway>(identity, config, parent);
}

bool CollabNetworkGateway::start(QString* error) {
  if (d->network && (d->network->isRunning() || d->network->isNetworkEnabled())) {
    return true;
  }
  d->destroyNetwork();
  CollabNetworkService* net = d->ensureNetwork();
  if (!net->setEnabled(true, error)) {
    d->destroyNetwork();
    return false;
  }
  return true;
}

void CollabNetworkGateway::stop() {
  d->destroyNetwork();
}

bool CollabNetworkGateway::isRunning() const {
  return d->network && d->network->isRunning();
}

bool CollabNetworkGateway::connectToEndpoint(const QString& host, quint16 port,
  const QString& password, QString* error) {
  if (!d->network) {
    if (error) {
      *error = QStringLiteral("Сетевой шлюз не запущен.");
    }
    return false;
  }
  const QString cleanHost = normalizeHostLiteral(host);
  const QString formattedHost = cleanHost.contains(QLatin1Char(':'))
    ? QStringLiteral("[%1]").arg(cleanHost)
    : cleanHost;
  const QString address = QStringLiteral("%1:%2")
    .arg(formattedHost, QString::number(port));
  const QString effectivePassword = password.isEmpty() ? d->roomPassword : password;
  return d->network->connectTo(address, effectivePassword, error);
}

bool CollabNetworkGateway::send(const PeerId& peer, ChannelId channel,
  const QByteArray& payload, QString* error) {
  if (!d->network) {
    if (error) {
      *error = QStringLiteral("Сетевой шлюз не запущен.");
    }
    return false;
  }
  return d->network->send(peer, channel, payload, error);
}

void CollabNetworkGateway::disconnectAll() {
  if (d->network) {
    d->network->disconnectAll();
  }
}

QVector<PeerSessionInfo> CollabNetworkGateway::peers() const {
  return d->network ? d->network->peers() : QVector<PeerSessionInfo>();
}

bool CollabNetworkGateway::isE2EEnabled() const {
  return d->network ? d->network->isE2EEnabled() : static_cast<bool>(d->crypto);
}
