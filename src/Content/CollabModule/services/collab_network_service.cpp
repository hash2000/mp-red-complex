#include "Content/CollabModule/services/collab_network_service.h"
#include "Content/CollabModule/services/collab_e2e.h"
#include "Content/UsersModule/services/users_service.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/system_options/system_option.h"
#include "Libs/Net/gns/gns_peer_transport.h"

#include <QHostAddress>
#include <QDataStream>
#include <QUdpSocket>

#include <utility>

namespace {

constexpr auto kAppId = "redcomplex.tools";
constexpr int kBoxPublicKeyBytes = 32;

bool parseAddress(const QString& address, QHostAddress* host, quint16* port,
	QString* error) {
	const auto trimmed = address.trimmed();
	const int separator = trimmed.lastIndexOf(QLatin1Char(':'));
	if (separator <= 0 || separator == trimmed.size() - 1) {
		if (error) {
			*error = QStringLiteral("Адрес должен быть в формате host:port.");
		}
		return false;
	}

	bool portOk = false;
	const auto parsedPort = trimmed.mid(separator + 1).toUShort(&portOk);
	if (!portOk || parsedPort == 0) {
		if (error) {
			*error = QStringLiteral("Некорректный порт в адресе.");
		}
		return false;
	}

	QHostAddress parsedHost;
	if (!parsedHost.setAddress(trimmed.left(separator))) {
		if (error) {
			*error = QStringLiteral("Некорректный адрес хоста.");
		}
		return false;
	}

	*host = parsedHost;
	*port = parsedPort;
	return true;
}

bool buildUserConfig(UsersService* users, TransportConfig& config, QString* error) {
	if (!users || !users->isAuthenticated() || users->currentUserHash().isEmpty()
		|| !users->identityCard()) {
		if (error) {
			*error = QStringLiteral(
				"Сетевой режим доступен только в профиле пользователя;"
				" профиль default и анонимный запуск запрещены.");
		}
		return false;
	}

	config = TransportConfig{};
	config.appId = QByteArray(kAppId);
	config.displayName = users->currentDisplayName();
	config.features = { QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard"),
		QStringLiteral("doc.chat"), QStringLiteral("media.assets"),
		QStringLiteral("collab.e2e.v1") };
	config.channels = {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
		{ 2, QStringLiteral("assets"), Reliability::Reliable, 64 * 1024 },
		{ 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
	};
	if (const auto card = users->identityCard()) {
		config.identity = *card;
		config.signTranscript = [service = users](const QByteArray& transcript) {
			return service->signMessage(transcript);
		};
	}
	return true;
}

QString optionName(const char* name) {
	return QString::fromLatin1(name);
}

} // namespace

class CollabNetworkService::Private {
public:
	Private(CollabNetworkService* q, std::shared_ptr<CommandContext> context,
		TransportFactory transportFactory, ConfigFactory configFactory,
		std::shared_ptr<ICollabCrypto> crypto)
		: q(q)
		, globalContext(std::move(context))
		, createTransport(std::move(transportFactory))
		, buildConfig(std::move(configFactory))
		, crypto(std::move(crypto)) {
	}

	CollabNetworkService* q = nullptr;
	std::shared_ptr<CommandContext> globalContext;
	TransportFactory createTransport;
	ConfigFactory buildConfig;
	std::shared_ptr<ICollabCrypto> crypto;
	std::unique_ptr<IPeerTransport> transport;
	QString roomPassword;
	bool enabled = false;
	bool applying = false;

	struct PeerSecurity {
		QByteArray boxPublicKey;
		bool e2e = false;
	};

	QHash<PeerId, PeerSecurity> security;
	QHash<PeerId, QHash<ChannelId, quint64>> outgoingSeq;
	CollabE2E::ReplayGuard incomingSeq;
	bool groupAuthority = false;
	bool groupReady = false;
	QByteArray roomKey;
	quint64 roomEpoch = 0;
	quint64 groupSeq = 0;
	QHash<PeerId, bool> peerGroupReady;
	CollabE2E::ReplayGuard groupReplay;

	bool sendPairwise(const PeerId& peer, ChannelId channel,
		const QByteArray& payload, QString* error) {
		const auto peerSecurity = security.constFind(peer);
		if (!transport || peerSecurity == security.constEnd() || !peerSecurity->e2e) {
			if (error) {
				*error = QStringLiteral("E2E-сессия с пиром не установлена.");
			}
			return false;
		}
		auto& channelSeq = outgoingSeq[peer];
		const quint64 seq = channelSeq.value(channel, 0) + 1;
		const QByteArray sealed = crypto->seal(peerSecurity->boxPublicKey,
			CollabE2E::encode(seq, payload));
		if (sealed.isEmpty()) {
			if (error) {
				*error = QStringLiteral("Не удалось запечатать E2E-сообщение.");
			}
			return false;
		}
		channelSeq.insert(channel, seq);
		auto* peerChannel = transport->channel(peer, channel);
		if (!peerChannel || peerChannel->send(sealed) != SendStatus::Ok) {
			if (error) {
				*error = QStringLiteral("Не удалось отправить сообщение пиру.");
			}
			return false;
		}
		return true;
	}

	void rotateRoomKey() {
		if (!groupAuthority || !crypto) {
			return;
		}
		roomKey = CollabE2E::generateRoomKey();
		roomEpoch++;
		groupSeq = 0;
		groupReady = true;
		peerGroupReady.clear();
		groupReplay.clear();
		const auto peers = security.keys();
		for (const auto& peer : peers) {
			QByteArray offer;
			offer.append(char(1));
			QDataStream stream(&offer, QIODevice::Append);
			stream.setByteOrder(QDataStream::BigEndian);
			stream << roomEpoch;
			offer.append(roomKey);
			sendPairwise(peer, 0, offer, nullptr);
		}
	}

	void sendKeyAck(const PeerId& peer) {
		QByteArray ack;
		ack.append(char(2));
		QDataStream stream(&ack, QIODevice::Append);
		stream.setByteOrder(QDataStream::BigEndian);
		stream << roomEpoch;
		sendPairwise(peer, 0, ack, nullptr);
	}

	bool readBool(const char* name, bool fallback) const {
		if (!globalContext) {
			return fallback;
		}
		return globalContext->variable(optionName(name), fallback).toBool();
	}

	int readInt(const char* name, int fallback) const {
		if (!globalContext) {
			return fallback;
		}
		return globalContext->variable(optionName(name), fallback).toInt();
	}

	bool startTransport(QString* error);
	void stopTransport();
	bool applyEnabled(bool value, QString* error);
	bool restartTransport(QString* error);
	void rollbackEnabled();
	void connectContext();
};

bool CollabNetworkService::Private::startTransport(QString* error) {
	if (transport && transport->isRunning()) {
		return true;
	}
	if (!createTransport) {
		if (error) {
			*error = QStringLiteral("Транспорт не настроен.");
		}
		return false;
	}

	auto created = createTransport();
	if (!created) {
		if (error) {
			*error = QStringLiteral("Не удалось создать сетевой транспорт.");
		}
		return false;
	}

	TransportConfig config;
	QString configError;
	if (!buildConfig || !buildConfig(config, &configError)) {
		if (error) {
			*error = configError;
		}
		return false;
	}

	config.listenPort = static_cast<quint16>(qBound(0,
		readInt(SystemOptions::kCollabListenPort, SystemOptions::kCollabListenPortDefault),
		65535));
	if (config.listenPort == 48620) {
		// Старое значение по умолчанию: два экземпляра на одной машине
		// получали один UDP-порт и могли подключаться сами к себе.
		emit q->connectionLog(QStringLiteral(
			"legacy-порт 48620 заменён на эфемерный"));
		config.listenPort = 0;
	}
	if (config.listenPort != 0) {
		QUdpSocket probe;
		if (!probe.bind(QHostAddress::Any, config.listenPort,
			QAbstractSocket::DontShareAddress)) {
			qWarning() << "CollabNetworkService: port"
				<< config.listenPort << "is busy, using ephemeral port";
			emit q->connectionLog(QStringLiteral(
				"порт %1 занят, выбран эфемерный").arg(config.listenPort));
			config.listenPort = 0;
		}
		else {
			probe.close();
		}
	}
	config.lanDiscovery = readBool(SystemOptions::kCollabDiscovery,
		SystemOptions::kCollabDiscoveryDefault);
	config.roomPassword = roomPassword.toUtf8();
	config.maxPeers = static_cast<quint32>(qBound(
		SystemOptions::kCollabMaxPeersMinimum,
		readInt(SystemOptions::kCollabMaxPeers, SystemOptions::kCollabMaxPeersDefault),
		SystemOptions::kCollabMaxPeersMaximum));

	created->setListener(q);
	if (!created->start(config)) {
		created->setListener(nullptr);
		if (error) {
			*error = QStringLiteral("Не удалось запустить сетевой транспорт (порт %1).")
				.arg(config.listenPort);
		}
		return false;
	}

	transport = std::move(created);
	return true;
}

void CollabNetworkService::Private::stopTransport() {
	if (!transport) {
		return;
	}
	transport->stop();
	transport.reset();
}

void CollabNetworkService::Private::rollbackEnabled() {
	if (!globalContext) {
		return;
	}
	applying = true;
	globalContext->setVariable(optionName(SystemOptions::kCollabEnabled), false);
	applying = false;
}

bool CollabNetworkService::Private::applyEnabled(bool value, QString* error) {
	if (value) {
		if (transport && transport->isRunning()) {
			enabled = true;
			return true;
		}
		if (!startTransport(error)) {
			enabled = false;
			rollbackEnabled();
			emit q->statusChanged();
			return false;
		}
		enabled = true;
		emit q->statusChanged();
		emit q->peersChanged();
		return true;
	}

	stopTransport();
	enabled = false;
	emit q->statusChanged();
	emit q->peersChanged();
	return true;
}

bool CollabNetworkService::Private::restartTransport(QString* error) {
	if (!enabled) {
		return true;
	}
	stopTransport();
	if (!startTransport(error)) {
		enabled = false;
		rollbackEnabled();
		emit q->statusChanged();
		return false;
	}
	emit q->statusChanged();
	emit q->peersChanged();
	return true;
}

void CollabNetworkService::Private::connectContext() {
	if (!globalContext) {
		return;
	}
	QObject::connect(globalContext.get(), &CommandContext::variableChanged, q,
		[this](const QString&, const QString& name, const QVariant&,
			const QVariant& value) {
			if (applying) {
				return;
			}
			if (name == optionName(SystemOptions::kCollabEnabled)) {
				QString error;
				if (!applyEnabled(value.toBool(), &error)) {
					emit q->errorOccurred(error);
				}
				return;
			}
			if (name == optionName(SystemOptions::kCollabDiscovery)) {
				if (transport && transport->isRunning()) {
					transport->setLanDiscoveryEnabled(value.toBool());
				}
				emit q->statusChanged();
				emit q->peersChanged();
				return;
			}
			if (!enabled) {
				return;
			}
			if (name == optionName(SystemOptions::kCollabListenPort)
				|| name == optionName(SystemOptions::kCollabMaxPeers)) {
				QString error;
				if (!restartTransport(&error)) {
					emit q->errorOccurred(error);
				}
			}
		});
}

CollabNetworkService::CollabNetworkService(UsersService* users,
	std::shared_ptr<CommandContext> globalContext, QObject* parent)
	: CollabNetworkService(std::move(globalContext),
		[]() -> std::unique_ptr<IPeerTransport> {
			return std::make_unique<GnsPeerTransport>();
		},
		[users, context = globalContext](TransportConfig& config, QString* error) {
			if (!buildUserConfig(users, config, error)) {
				return false;
			}
			config.capabilities.insert(QStringLiteral("collab.server"),
				context ? context->variable(QStringLiteral("collab.server"), false)
					.toBool() : false);
			config.discoveryAnnounce = true;
			return true;
		},
		std::make_shared<UsersCollabCrypto>(users), parent) {
	if (users) {
		connect(users, &UsersService::loggedOut, this, [this] {
			QString error;
			if (isNetworkEnabled()) {
				setEnabled(false, &error);
			}
		});
	}
}

CollabNetworkService::CollabNetworkService(std::shared_ptr<CommandContext> globalContext,
	TransportFactory transportFactory, ConfigFactory configFactory,
	std::shared_ptr<ICollabCrypto> crypto, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this, std::move(globalContext),
		std::move(transportFactory), std::move(configFactory), std::move(crypto))) {
	d->connectContext();

	// Сеть всегда стартует выключенной: сохранённое в профиле значение
	// `collab.enabled = true` не поднимает транспорт при создании службы.
	if (d->globalContext
		&& d->globalContext->variable(optionName(SystemOptions::kCollabEnabled), false)
			.toBool()) {
		d->applying = true;
		d->globalContext->setVariable(optionName(SystemOptions::kCollabEnabled), false);
		d->applying = false;
	}
}

CollabNetworkService::~CollabNetworkService() {
	d->stopTransport();
}

bool CollabNetworkService::isNetworkEnabled() const {
	return d->enabled;
}

bool CollabNetworkService::isRunning() const {
	return d->transport && d->transport->isRunning();
}

bool CollabNetworkService::isE2EEnabled() const {
	return d->crypto != nullptr;
}

void CollabNetworkService::setGroupKeyAuthority(bool enabled) {
	if (enabled == d->groupAuthority) {
		return;
	}
	d->groupAuthority = enabled;
	if (!enabled) {
		d->groupReady = false;
		d->peerGroupReady.clear();
		d->roomKey.clear();
		d->roomEpoch = 0;
		d->groupSeq = 0;
		d->groupReplay.clear();
		return;
	}
	if (d->crypto && d->transport && !d->security.isEmpty()) {
		d->rotateRoomKey();
	}
}

bool CollabNetworkService::isGroupKeyAuthority() const {
	return d->groupAuthority;
}

quint64 CollabNetworkService::groupEpoch() const {
	return d->roomEpoch;
}

std::shared_ptr<CommandContext> CollabNetworkService::globalContext() const {
	return d->globalContext;
}

quint16 CollabNetworkService::localPort() const {
	return d->transport ? d->transport->localPort() : 0;
}

PeerId CollabNetworkService::localPeerId() const {
	return d->transport ? d->transport->localPeerId() : PeerId{};
}

QVector<PeerInfo> CollabNetworkService::discoveredPeers() const {
	return d->transport ? d->transport->discoveredPeers() : QVector<PeerInfo>{};
}

QVector<PeerSessionInfo> CollabNetworkService::peers() const {
	return d->transport ? d->transport->peers() : QVector<PeerSessionInfo>{};
}

IPeerChannel* CollabNetworkService::channel(const PeerId& peer, ChannelId id) {
	return d->transport ? d->transport->channel(peer, id) : nullptr;
}

bool CollabNetworkService::send(const PeerId& peer, ChannelId channel,
	const QByteArray& payload, QString* error) {
	if (error) {
		error->clear();
	}
	if (!d->transport) {
		if (error) {
			*error = QStringLiteral("Сетевой транспорт не запущен.");
		}
		return false;
	}
	const auto security = d->security.constFind(peer);
	QByteArray wire = payload;
	if (d->crypto) {
		if (security == d->security.constEnd() || !security->e2e) {
			if (error) {
				*error = QStringLiteral("E2E-сессия с пиром не установлена.");
			}
			return false;
		}
		if (d->groupReady && d->peerGroupReady.value(peer, false)) {
			const quint64 seq = ++d->groupSeq;
			wire = CollabE2E::sealGroup(d->roomKey, d->roomEpoch, channel, seq,
				payload);
			if (wire.isEmpty()) {
				if (error) {
					*error = QStringLiteral("Не удалось запечатать групповое E2E-сообщение.");
				}
				return false;
			}
			auto* peerChannel = d->transport->channel(peer, channel);
			if (!peerChannel || peerChannel->send(wire) != SendStatus::Ok) {
				if (error) {
					*error = QStringLiteral("Не удалось отправить сообщение пиру.");
				}
				return false;
			}
			return true;
		}
		return d->sendPairwise(peer, channel, payload, error);
	}

	auto* peerChannel = d->transport->channel(peer, channel);
	if (!peerChannel || peerChannel->send(wire) != SendStatus::Ok) {
		if (error) {
			*error = QStringLiteral("Не удалось отправить сообщение пиру.");
		}
		return false;
	}
	return true;
}

bool CollabNetworkService::setEnabled(bool enabled, QString* error) {
	if (d->globalContext) {
		const bool current = d->globalContext
			->variable(optionName(SystemOptions::kCollabEnabled), false).toBool();
		if (current != enabled) {
			d->applying = true;
			d->globalContext->setVariable(optionName(SystemOptions::kCollabEnabled), enabled);
			d->applying = false;
		}
	}
	return d->applyEnabled(enabled, error);
}

bool CollabNetworkService::setListenPort(quint16 port, QString* error) {
	if (!d->globalContext) {
		if (error) {
			*error = QStringLiteral("Нет глобального контекста для параметра порта.");
		}
		return false;
	}
	const int current = d->globalContext
		->variable(optionName(SystemOptions::kCollabListenPort),
			SystemOptions::kCollabListenPortDefault).toInt();
	if (current == static_cast<int>(port)) {
		return true;
	}
	d->applying = true;
	d->globalContext->setVariable(optionName(SystemOptions::kCollabListenPort),
		static_cast<int>(port));
	d->applying = false;
	if (d->enabled) {
		return d->restartTransport(error);
	}
	return true;
}

void CollabNetworkService::setRoomPassword(const QString& password) {
	d->roomPassword = password;
}

bool CollabNetworkService::isDiscoveryEnabled() const {
	return d->readBool(SystemOptions::kCollabDiscovery,
		SystemOptions::kCollabDiscoveryDefault);
}

bool CollabNetworkService::setDiscoveryEnabled(bool enabled, QString* error) {
	if (error) {
		error->clear();
	}
	if (!d->globalContext) {
		if (error) {
			*error = QStringLiteral("Нет глобального контекста.");
		}
		return false;
	}
	if (isDiscoveryEnabled() != enabled) {
		d->applying = true;
		d->globalContext->setVariable(optionName(SystemOptions::kCollabDiscovery),
			enabled);
		d->applying = false;
	}
	if (d->transport && d->transport->isRunning()) {
		d->transport->setLanDiscoveryEnabled(enabled);
	}
	emit statusChanged();
	emit peersChanged();
	return true;
}

bool CollabNetworkService::connectTo(const QHostAddress& address, quint16 port,
	const QString& password, QString* error) {
	if (!isRunning()) {
		if (!setEnabled(true, error)) {
			return false;
		}
	}
	if (!d->transport) {
		if (error) {
			*error = QStringLiteral("Сетевой транспорт не запущен.");
		}
		return false;
	}

	PeerInfo peer;
	peer.address = address;
	peer.port = port;
	peer.appId = QByteArray(kAppId);
	for (const auto& candidate : d->transport->discoveredPeers()) {
		if (candidate.port == port && candidate.address == address) {
			peer.id = candidate.id;
			peer.displayName = candidate.displayName;
			break;
		}
	}

	if (!d->transport->connectTo(peer, password)) {
		emit connectionLog(QStringLiteral("connect %1:%2: транспорт отказал")
			.arg(address.toString()).arg(port));
		if (error) {
			*error = QStringLiteral("Не удалось начать подключение к %1:%2.")
				.arg(address.toString()).arg(port);
		}
		return false;
	}
	emit connectionLog(QStringLiteral("connect → %1:%2 (%3)")
		.arg(address.toString()).arg(port)
		.arg(QString::fromLatin1(peer.id)));
	return true;
}

bool CollabNetworkService::connectTo(const QString& address, const QString& password,
	QString* error) {
	QHostAddress host;
	quint16 port = 0;
	if (!parseAddress(address, &host, &port, error)) {
		return false;
	}
	return connectTo(host, port, password, error);
}

void CollabNetworkService::disconnectPeer(const PeerId& peer,
	DisconnectReason reason) {
	if (d->transport) {
		d->transport->disconnect(peer, reason);
	}
}

void CollabNetworkService::disconnectAll() {
	if (!d->transport) {
		return;
	}
	const auto active = d->transport->peers();
	for (const auto& peer : active) {
		d->transport->disconnect(peer.id, DisconnectReason::LocalRequest);
	}
}

void CollabNetworkService::refreshPeers() {
	emit peersChanged();
	emit statusChanged();
}

void CollabNetworkService::onPeerDiscovered(const PeerInfo& peer) {
	emit peerDiscovered(peer);
	emit peersChanged();
}

void CollabNetworkService::onPeerLost(const PeerId& peer) {
	emit peerLost(peer);
	emit peersChanged();
}

void CollabNetworkService::onPeerConnected(const PeerSessionInfo& session) {
	Private::PeerSecurity security;
	security.boxPublicKey = session.identity.boxPublicKey;
	security.e2e = d->crypto
		&& session.features.contains(QStringLiteral("collab.e2e.v1"))
		&& security.boxPublicKey.size() == kBoxPublicKeyBytes;
	if (d->crypto && !security.e2e) {
		emit connectionLog(QStringLiteral(
			"peer %1: E2E недоступно (features=%2, box=%3)")
			.arg(session.displayName,
				session.features.join(QLatin1Char(',')),
				QString::number(security.boxPublicKey.size())));
		emit errorOccurred(QStringLiteral(
			"Пир %1 не поддерживает обязательное E2E-шифрование.")
			.arg(session.displayName));
		if (d->transport) {
			d->transport->disconnect(session.id, DisconnectReason::ProtocolError);
		}
		return;
	}
	d->security.insert(session.id, security);
	d->outgoingSeq.remove(session.id);
	d->incomingSeq.reset(session.id);
	if (d->groupAuthority) {
		d->rotateRoomKey();
	}
	emit peerConnected(session);
	emit connectionLog(QStringLiteral("peer %1 подключён (E2E)")
		.arg(session.displayName));
	emit peersChanged();
	emit statusChanged();
}

void CollabNetworkService::onPeerDisconnected(const PeerId& peer,
	DisconnectReason reason) {
	d->security.remove(peer);
	d->outgoingSeq.remove(peer);
	d->incomingSeq.reset(peer);
	d->peerGroupReady.remove(peer);
	if (d->groupAuthority && !d->security.isEmpty()) {
		d->rotateRoomKey();
	}
	emit peerDisconnected(peer, reason);
	emit connectionLog(QStringLiteral("peer %1 отключён (reason=%2)")
		.arg(QString::fromLatin1(peer)).arg(static_cast<int>(reason)));
	emit peersChanged();
	emit statusChanged();
}

void CollabNetworkService::onChannelOpened(const PeerId& peer,
	const ChannelSpec& channel) {
	emit channelOpened(peer, channel);
}

void CollabNetworkService::onMessage(const PeerId& peer, ChannelId channel,
	const QByteArray& payload) {
	if (d->groupReady && payload.startsWith(QByteArrayLiteral("CGRP"))) {
		quint64 epoch = 0;
		quint16 groupChannel = 0;
		quint64 seq = 0;
		const auto body = CollabE2E::openGroup(d->roomKey, payload, &epoch,
			&groupChannel, &seq);
		if (!body || epoch != d->roomEpoch || groupChannel != channel) {
			return;
		}
		if (!d->groupReplay.accept(peer, channel, seq)) {
			return;
		}
		emit messageReceived(peer, channel, *body);
		return;
	}
	const auto security = d->security.constFind(peer);
	if (security != d->security.constEnd() && security->e2e) {
		if (!d->crypto) {
			return;
		}
		const auto plaintext = d->crypto->open(security->boxPublicKey, payload);
		if (!plaintext) {
			emit errorOccurred(QStringLiteral(
				"E2E: не удалось расшифровать сообщение от пира."));
			return;
		}
		quint64 seq = 0;
		const auto body = CollabE2E::decode(*plaintext, &seq);
		if (!body || !d->incomingSeq.accept(peer, channel, seq)) {
			return;
		}
		if (!d->groupAuthority && !body->isEmpty()
			&& static_cast<quint8>(body->at(0)) == 1
			&& body->size() >= 1 + 8 + 32) {
			QDataStream stream(*body);
			stream.setByteOrder(QDataStream::BigEndian);
			char type = 0;
			quint64 epoch = 0;
			stream >> type;
			stream >> epoch;
			if (type == 1) {
				const QByteArray key = body->mid(9, 32);
				if (key.size() == 32) {
					d->roomKey = key;
					d->roomEpoch = epoch;
					d->groupReady = true;
					d->peerGroupReady[peer] = true;
					d->groupReplay.reset(peer);
					d->sendKeyAck(peer);
					return;
				}
			}
		}
		if (!body->isEmpty() && static_cast<quint8>(body->at(0)) == 2
			&& body->size() >= 9) {
			QDataStream stream(*body);
			stream.setByteOrder(QDataStream::BigEndian);
			char type = 0;
			quint64 epoch = 0;
			stream >> type >> epoch;
			if (type == 2 && epoch == d->roomEpoch) {
				d->peerGroupReady[peer] = true;
				return;
			}
		}
		emit messageReceived(peer, channel, *body);
		return;
	}
	emit messageReceived(peer, channel, payload);
}

void CollabNetworkService::onTransportError(const QString& context,
	const QString& message) {
	emit connectionLog(QStringLiteral("transport %1: %2").arg(context, message));
	emit transportError(context, message);
	emit errorOccurred(context.isEmpty() ? message
		: QStringLiteral("%1: %2").arg(context, message));
}
