#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/Collab/e2e/collab_e2e.h"
#include "Libs/Collab/e2e/collab_e2e_session.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#if defined(REDCOMPLEX_WITH_GNS)
#include "Libs/Net/gns/gns_peer_transport.h"
#endif
#include "Libs/Net/loopback/loopback_transport.h"
#include "Libs/Net/nat/p2p_signal_codec.h"
#include "Libs/Net/nat/stun_client.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"

#include <QHostAddress>
#include <QHostInfo>
#include <QDataStream>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QUdpSocket>

#include <utility>

namespace {

constexpr auto kAppId = "redcomplex.tools";

bool parseAddress(const QString& address, QHostAddress* host, quint16* port,
	QString* hostName, QString* error) {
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

	QString hostPart = trimmed.left(separator).trimmed();
	if (hostPart.startsWith(QLatin1Char('[')) && hostPart.endsWith(QLatin1Char(']'))) {
		hostPart = hostPart.mid(1, hostPart.size() - 2);
	}

	QHostAddress parsedHost;
	if (parsedHost.setAddress(hostPart)) {
		*host = parsedHost;
		*port = parsedPort;
		if (hostName) {
			hostName->clear();
		}
		return true;
	}
	if (hostName && !hostPart.isEmpty() && !hostPart.contains(QLatin1Char(' '))) {
		*hostName = hostPart;
		*port = parsedPort;
		return true;
	}
	if (error) {
		*error = QStringLiteral("Некорректный адрес хоста.");
	}
	return false;
}

bool normalizeExternalHostPort(const QString& input, QString* normalized,
	QString* error) {
	const QString trimmed = input.trimmed();
	if (trimmed.isEmpty()) {
		if (normalized) {
			normalized->clear();
		}
		return true;
	}
	const int separator = trimmed.lastIndexOf(QLatin1Char(':'));
	if (separator <= 0 || separator == trimmed.size() - 1) {
		if (error) {
			*error = QStringLiteral("Внешний адрес должен быть host:port или [IPv6]:port.");
		}
		return false;
	}
	bool portOk = false;
	const quint16 port = trimmed.mid(separator + 1).toUShort(&portOk);
	if (!portOk || port == 0) {
		if (error) {
			*error = QStringLiteral("Порт внешнего адреса должен быть в диапазоне 1..65535.");
		}
		return false;
	}
	QString host = trimmed.left(separator).trimmed();
	if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']'))) {
		host = host.mid(1, host.size() - 2);
	}
	if (host.isEmpty() || host.contains(QRegularExpression(QStringLiteral("\\s")))) {
		if (error) {
			*error = QStringLiteral("Некорректный хост во внешнем адресе.");
		}
		return false;
	}
	QHostAddress parsedIp;
	QString canonicalHost = host;
	if (parsedIp.setAddress(host)) {
		parsedIp.toString();
		canonicalHost = parsedIp.toString();
	}
	if (normalized) {
		if (canonicalHost.contains(QLatin1Char(':'))) {
			*normalized = QStringLiteral("[%1]:%2").arg(canonicalHost).arg(port);
		}
		else {
			*normalized = QStringLiteral("%1:%2").arg(canonicalHost).arg(port);
		}
	}
	return true;
}

QString optionName(const char* name) {
	return QString::fromLatin1(name);
}

QString transportKindOf(const IPeerTransport* transport) {
	if (!transport) {
		return QStringLiteral("none");
	}
#if defined(REDCOMPLEX_WITH_GNS)
	if (dynamic_cast<const GnsPeerTransport*>(transport)) {
		return QStringLiteral("gns");
	}
#endif
	if (dynamic_cast<const TcpPeerTransport*>(transport)) {
		return QStringLiteral("tcp");
	}
	if (dynamic_cast<const LoopbackTransport*>(transport)) {
		return QStringLiteral("loopback");
	}
	return QStringLiteral("other");
}

std::unique_ptr<IPeerTransport> createDefaultTransport(
	const std::shared_ptr<CommandContext>& context) {
	QString kind = CollabNetworkService::defaultTransportKind();
	if (context) {
		kind = context->variable(optionName(SystemOptions::kCollabTransport), kind)
			.toString().trimmed().toLower();
	}
	if (kind == QLatin1String("gns")) {
#if defined(REDCOMPLEX_WITH_GNS)
		return std::make_unique<GnsPeerTransport>();
#endif
	}
	return std::make_unique<TcpPeerTransport>(false);
}

} // namespace

QByteArray P2PSignalEnvelope::encode(const P2PSignalMessage& message) {
	QJsonObject object;
	object.insert(QStringLiteral("v"), 1);
	object.insert(QStringLiteral("type"), QStringLiteral("p2p-signal"));
	object.insert(QStringLiteral("from"), QString::fromLatin1(message.from));
	object.insert(QStringLiteral("to"), QString::fromLatin1(message.to));
	object.insert(QStringLiteral("ttl"), message.ttl);
	object.insert(QStringLiteral("data"), QString::fromLatin1(
		message.data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<P2PSignalMessage> P2PSignalEnvelope::decode(
	const QByteArray& payload, QString* error) {
	if (error) {
		error->clear();
	}
	if (payload.isEmpty() || payload.size() > 128 * 1024) {
		if (error) {
			*error = QStringLiteral("Неверный размер p2p-signal.");
		}
		return std::nullopt;
	}
	const auto document = QJsonDocument::fromJson(payload);
	if (!document.isObject()) {
		if (error) {
			*error = QStringLiteral("p2p-signal не является JSON-объектом.");
		}
		return std::nullopt;
	}
	const QJsonObject object = document.object();
	if (object.value(QStringLiteral("type")).toString() != QLatin1String("p2p-signal")) {
		if (error) {
			*error = QStringLiteral("Неизвестный тип сигнала.");
		}
		return std::nullopt;
	}
	P2PSignalMessage result;
	result.from = normalizePeerId(object.value(QStringLiteral("from")).toString().toLatin1());
	result.to = normalizePeerId(object.value(QStringLiteral("to")).toString().toLatin1());
	result.ttl = object.value(QStringLiteral("ttl")).toInt(-1);
	const QByteArray data = QByteArray::fromBase64(
		object.value(QStringLiteral("data")).toString().toLatin1(),
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
	if (result.from.isEmpty() || result.to.isEmpty() || result.ttl < 0 || result.ttl > 16
		|| data.isEmpty() || data.size() > 64 * 1024) {
		if (error) {
			*error = QStringLiteral("Некорректные поля p2p-signal.");
		}
		return std::nullopt;
	}
	result.data = data;
	return result;
}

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
		e2eSession = std::make_unique<CollabE2ESession>(this->crypto,
			[this](const PeerId& peer, ChannelId channel, const QByteArray& bytes,
				QString* error) -> bool {
				if (!transport) {
					if (error) {
						*error = QStringLiteral("Сетевой транспорт не запущен.");
					}
					return false;
				}
				auto* peerChannel = transport->channel(peer, channel);
				if (!peerChannel || peerChannel->send(bytes) != SendStatus::Ok) {
					if (error) {
						*error = QStringLiteral("Не удалось отправить сообщение пиру.");
					}
					return false;
				}
				return true;
			});
	}

	CollabNetworkService* q = nullptr;
	std::shared_ptr<CommandContext> globalContext;
	TransportFactory createTransport;
	ConfigFactory buildConfig;
	std::shared_ptr<ICollabCrypto> crypto;
	std::unique_ptr<IPeerTransport> transport;
	QString roomPassword;
	IdentityCard localCard;
	std::function<QByteArray(const QByteArray&)> transcriptSigner;
	bool enabled = false;
	bool applying = false;
	std::unique_ptr<NatPortMapper> natMapper;
	bool lastNatMapped = false;
	QString lastNatError;
	std::unique_ptr<StunClient> stunClient;
	QTimer* stunTimer = nullptr;
#if defined(REDCOMPLEX_WITH_GNS)
	GnsPeerTransport* gns = nullptr;
#endif
	bool manualSignaling = false;
	QVector<QByteArray> manualOutbox;
	QHash<PeerId, PeerId> signalNextHop;

	std::unique_ptr<CollabE2ESession> e2eSession;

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

	QString readString(const char* name, const QString& fallback) const {
		if (!globalContext) {
			return fallback;
		}
		return globalContext->variable(optionName(name), fallback).toString();
	}

	QString normalizedStunServers() const {
		return readString(SystemOptions::kCollabStunServers, QString())
			.replace(QRegularExpression(QStringLiteral("[;,\\s]+")), QStringLiteral(","))
			.trimmed();
	}

	bool startTransport(QString* error);
	void stopTransport();
	bool applyEnabled(bool value, QString* error);
	bool restartTransport(QString* error);
	void rollbackEnabled();
	void connectContext();
	void applyNatMode();
	void publishNatMetrics();
	void refreshStun();
	void ensureStunClient();
	bool sendCustomSignalPacket(const PeerId& remotePeer, const QByteArray& packet);
	bool handleSignalEnvelope(const PeerId& immediatePeer, ChannelId channel,
		const QByteArray& payload);
	bool isPeerSessionConnected(const PeerId& peer) const;
	bool isGnsActive() const {
		return q->transportKind() == QLatin1String("gns");
	}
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
	localCard = config.identity;
	transcriptSigner = config.signTranscript;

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
	const bool isTcp = dynamic_cast<TcpPeerTransport*>(created.get()) != nullptr;
	const bool isGns = transportKindOf(created.get()) == QLatin1String("gns");
	if (isTcp) {
		config.lanDiscovery = false;
		config.discoveryAnnounce = false;
	}
	config.roomPassword = roomPassword.toUtf8();
	config.maxPeers = static_cast<quint32>(qBound(
		SystemOptions::kCollabMaxPeersMinimum,
		readInt(SystemOptions::kCollabMaxPeers, SystemOptions::kCollabMaxPeersDefault),
		SystemOptions::kCollabMaxPeersMaximum));
	config.enableP2P = isGns && readString(SystemOptions::kCollabNatMode,
		QString::fromLatin1(SystemOptions::kCollabNatModeOff)) == QLatin1String("auto");
	config.stunServers = normalizedStunServers();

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
#if defined(REDCOMPLEX_WITH_GNS)
	gns = dynamic_cast<GnsPeerTransport*>(transport.get());
	if (gns) {
		gns->setCustomSignalCallback([this](const PeerId& remotePeer,
			const QByteArray& packet) {
			sendCustomSignalPacket(remotePeer, packet);
		});
	}
#endif
	applyNatMode();
	return true;
}

void CollabNetworkService::Private::stopTransport() {
	if (natMapper) {
		natMapper->removeMapping();
		publishNatMetrics();
	}
	manualOutbox.clear();
	signalNextHop.clear();
	if (transport) {
#if defined(REDCOMPLEX_WITH_GNS)
		if (gns) {
			gns->setCustomSignalCallback(nullptr);
		}
#endif
		transport->stop();
		transport.reset();
	}
#if defined(REDCOMPLEX_WITH_GNS)
	gns = nullptr;
#endif
	emit q->natStatusChanged();
}

bool CollabNetworkService::Private::isPeerSessionConnected(const PeerId& peer) const {
	if (!transport) {
		return false;
	}
	for (const auto& session : transport->peers()) {
		if (session.id == peer) {
			return true;
		}
	}
	return false;
}

void CollabNetworkService::Private::publishNatMetrics() {
	auto* metrics = MetricsService::active();
	const NatMappingInfo info = natMapper ? natMapper->info() : NatMappingInfo{};
	if (metrics) {
		metrics->setGauge(QStringLiteral("redcomplex.collab.nat.mapped"),
			info.mapped ? 1.0 : 0.0);
		metrics->setGauge(QStringLiteral("redcomplex.collab.nat.cgnat"),
			info.cgnatOrDoubleNat ? 1.0 : 0.0);
	}
	if (!lastNatMapped && info.mapped && metrics) {
		metrics->addCounter(QStringLiteral("redcomplex.collab.nat.mappings"), 1);
	}
	if (info.mapped) {
		lastNatError.clear();
	}
	else if (!info.error.isEmpty() && info.error != lastNatError && metrics) {
		metrics->addCounter(QStringLiteral("redcomplex.collab.nat.failures"), 1);
	}
	lastNatMapped = info.mapped;
	if (!info.mapped && info.error.isEmpty()) {
		lastNatError.clear();
	}
	else if (!info.error.isEmpty()) {
		lastNatError = info.error;
	}
}

void CollabNetworkService::Private::applyNatMode() {

	const bool autoMode = readString(SystemOptions::kCollabNatMode,
		QString::fromLatin1(SystemOptions::kCollabNatModeOff)) == QLatin1String("auto");
	const bool gnsActive = isGnsActive();
#if defined(REDCOMPLEX_WITH_GNS)
	if (gnsActive && gns && transport && transport->isRunning()) {
		gns->setP2PEnabled(autoMode);
		gns->setStunServers(normalizedStunServers());
	}
#endif
	if (gnsActive && autoMode && transport && transport->isRunning()) {
		if (!natMapper) {
			natMapper = std::make_unique<NatPortMapper>(q);
			QObject::connect(natMapper.get(), &NatPortMapper::mappingChanged, q,
				[this] { publishNatMetrics(); emit q->natStatusChanged(); });
		}
		const quint16 keepExternal = natMapper->isMapped()
			? natMapper->info().externalPort : 0;
		natMapper->startMapping(q->localPort(), keepExternal);
	}
	else if (natMapper) {
		natMapper->removeMapping();
	}
	publishNatMetrics();
	emit q->natStatusChanged();
}

void CollabNetworkService::Private::ensureStunClient() {
	if (stunClient) {
		return;
	}
	stunClient = std::make_unique<StunClient>(q);
	QObject::connect(stunClient.get(), &StunClient::observationChanged, q, [this] {
		const StunObservation observed = stunClient->observation();
		if (natMapper && natMapper->isMapped() && observed.valid) {
			natMapper->evaluateObservation(observed.address, observed.port);
		}
		emit q->natStatusChanged();
	});
	if (!stunTimer) {
		stunTimer = new QTimer(q);
		stunTimer->setInterval(30000);
		QObject::connect(stunTimer, &QTimer::timeout, q, [this] { refreshStun(); });
	}
}

void CollabNetworkService::Private::refreshStun() {
	const QStringList servers = normalizedStunServers().split(',', Qt::SkipEmptyParts);
	if (servers.isEmpty()) {
		if (stunTimer) {
			stunTimer->stop();
		}
		if (stunClient) {
			stunClient->stop();
		}
		return;
	}
	ensureStunClient();
	stunTimer->start();
	stunClient->start(servers, 4000);
}

bool CollabNetworkService::Private::sendCustomSignalPacket(
	const PeerId& remotePeer, const QByteArray& packet) {
	if (!transport || !transport->isRunning() || remotePeer.isEmpty()) {
		return false;
	}
	if (manualSignaling) {
		if (manualOutbox.size() < 64) {
			manualOutbox.append(packet);
		}
		return true;
	}
	const PeerId local = q->localPeerId();
	const PeerId target = normalizePeerId(remotePeer);
	PeerId nextHop;
	if (isPeerSessionConnected(target)) {
		nextHop = target;
	}
	else {
		nextHop = signalNextHop.value(target);
	}
	if (nextHop.isEmpty()) {
		emit q->connectionLog(QStringLiteral(
			"p2p-signal: нет маршрута к пиру %1 — нужен общий пир или ручной код RCSI1")
			.arg(QString::fromLatin1(target.left(8))));
		return false;
	}
	P2PSignalMessage message;
	message.from = local;
	message.to = target;
	message.ttl = 3;
	message.data = packet;
	QString error;
	return q->send(nextHop, 0, P2PSignalEnvelope::encode(message), &error);
}

bool CollabNetworkService::Private::handleSignalEnvelope(
	const PeerId& immediatePeer, ChannelId channel, const QByteArray& payload) {
	if (channel != 0 || !payload.contains("\"p2p-signal\"")) {
		return false;
	}
	const auto message = P2PSignalEnvelope::decode(payload, nullptr);
	if (!message) {
		return true;
	}
	const PeerId origin = normalizePeerId(message->from);
	const PeerId dest = normalizePeerId(message->to);
	const PeerId fromNeighbor = normalizePeerId(immediatePeer);
	if (!fromNeighbor.isEmpty() && fromNeighbor != origin) {
		signalNextHop[origin] = fromNeighbor;
	}
	const PeerId self = normalizePeerId(q->localPeerId());
	if (dest == self) {
#if defined(REDCOMPLEX_WITH_GNS)
		if (gns) {
			gns->receiveCustomSignal(origin, message->data);
		}
#endif
		return true;
	}
	if (message->ttl <= 1) {
		return true;
	}
	PeerId nextHop;
	if (isPeerSessionConnected(dest)) {
		nextHop = dest;
	}
	else {
		nextHop = signalNextHop.value(dest);
	}
	if (nextHop.isEmpty() || nextHop == self) {
		return true;
	}
	P2PSignalMessage forward = *message;
	forward.ttl = message->ttl - 1;
	QString error;
	q->send(nextHop, 0, P2PSignalEnvelope::encode(forward), &error);
	return true;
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
			if (name == optionName(SystemOptions::kCollabNatMode)) {
				applyNatMode();
				return;
			}
			if (name == optionName(SystemOptions::kCollabStunServers)) {
#if defined(REDCOMPLEX_WITH_GNS)
				if (gns && transport && transport->isRunning()) {
					gns->setStunServers(normalizedStunServers());
				}
#endif
				refreshStun();
				return;
			}
			if (name == optionName(SystemOptions::kCollabExternalAddress)) {
				emit q->natStatusChanged();
				return;
			}
			if (!enabled) {
				return;
			}
			if (name == optionName(SystemOptions::kCollabListenPort)
				|| name == optionName(SystemOptions::kCollabMaxPeers)
				|| name == optionName(SystemOptions::kCollabTransport)) {
				QString error;
				if (!restartTransport(&error)) {
					emit q->errorOccurred(error);
				}
			}
		});
}

CollabNetworkService::CollabNetworkService(std::shared_ptr<CommandContext> globalContext,
	TransportFactory transportFactory, ConfigFactory configFactory,
	std::shared_ptr<ICollabCrypto> crypto, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this, std::move(globalContext),
		transportFactory ? std::move(transportFactory)
			: TransportFactory([context = globalContext]() {
				return createDefaultTransport(context);
			}),
		std::move(configFactory), std::move(crypto))) {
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
	d->refreshStun();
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

QString CollabNetworkService::transportKind() const {
	return transportKindOf(d->transport.get());
}

bool CollabNetworkService::isGnsTransportActive() const {
	return transportKind() == QLatin1String("gns");
}

bool CollabNetworkService::isGnsCompiledIn() {
#if defined(REDCOMPLEX_WITH_GNS)
	return true;
#else
	return false;
#endif
}

QString CollabNetworkService::defaultTransportKind() {
#if defined(REDCOMPLEX_WITH_GNS)
	return QStringLiteral("gns");
#else
	return QStringLiteral("tcp");
#endif
}

bool CollabNetworkService::isE2EEnabled() const {
	return d->e2eSession->isE2EEnabled();
}

void CollabNetworkService::setGroupKeyAuthority(bool enabled) {
	d->e2eSession->setGroupAuthority(enabled);
}

bool CollabNetworkService::isGroupKeyAuthority() const {
	return d->e2eSession->isGroupKeyAuthority();
}

quint64 CollabNetworkService::groupEpoch() const {
	return d->e2eSession->groupEpoch();
}

bool CollabNetworkService::hasGroupRoomKey() const {
	return d->e2eSession->hasGroupRoomKey();
}

QByteArray CollabNetworkService::sealGroupForOrigin(ChannelId channel,
	const QByteArray& originPeerId, const QByteArray& payload) {
	return d->e2eSession->sealGroupForOrigin(channel, originPeerId, payload);
}

std::optional<QByteArray> CollabNetworkService::openRelayedGroup(
	ChannelId channel, const QByteArray& originPeerId, const QByteArray& sealed) {
	return d->e2eSession->openRelayedGroup(channel, originPeerId, sealed);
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

TransportStats CollabNetworkService::transportStats() const {
	return d->transport ? d->transport->stats() : TransportStats{};
}

int CollabNetworkService::relayedSessionCount() const {
#if defined(REDCOMPLEX_WITH_GNS)
	return (d->gns && d->transport && d->transport->isRunning())
		? d->gns->relayedConnectionCount() : 0;
#else
	return 0;
#endif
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
	return d->e2eSession->send(peer, channel, payload, error);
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

bool CollabNetworkService::connectToPeer(const PeerInfo& peer,
	const QString& password, QString* error) {
	if (error) {
		*error = QString();
	}
	if (peer.id.isEmpty() && (peer.address.isNull() || peer.port == 0)) {
		if (error) {
			*error = QStringLiteral("Для подключения нужен peerId или адрес host:port.");
		}
		return false;
	}
	if (!isRunning() && !setEnabled(true, error)) {
		return false;
	}
	if (!d->transport) {
		if (error) {
			*error = QStringLiteral("Сетевой транспорт не запущен.");
		}
		return false;
	}
	const PeerId normalizedId = normalizePeerId(peer.id);
	if (!normalizedId.isEmpty()) {
		for (const auto& session : d->transport->peers()) {
			if (normalizePeerId(session.id) == normalizedId) {
				return true;
			}
		}
	}
	PeerInfo target = peer;
	if (target.appId.isEmpty()) {
		target.appId = QByteArray(kAppId);
	}
	const QString effectivePassword = password.isEmpty() ? d->roomPassword : password;
	if (!d->transport->connectTo(target, effectivePassword)) {
		if (error) {
			*error = QStringLiteral("Транспорт отклонил подключение к пиру %1.")
				.arg(QString::fromLatin1(peer.id));
		}
		return false;
	}
	return true;
}

QByteArray CollabNetworkService::signTranscriptData(const QByteArray& data) const {
	return d->transcriptSigner ? d->transcriptSigner(data) : QByteArray();
}

IdentityCard CollabNetworkService::localIdentityCard() const {
	return d->localCard;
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
	QString target = address.trimmed();
	if (target.startsWith(QLatin1String("p2p:"), Qt::CaseInsensitive)) {
		return connectP2P(target.mid(4), error);
	}
	if (target.startsWith(QLatin1String("tcp://"), Qt::CaseInsensitive)) {
		target = target.mid(6).trimmed();
	}
	else if (target.startsWith(QLatin1String("tls://"), Qt::CaseInsensitive)) {
		target = target.mid(6).trimmed();
	}
	QHostAddress host;
	quint16 port = 0;
	QString hostName;
	if (!parseAddress(target, &host, &port, &hostName, error)) {
		return false;
	}
	if (host.isNull() && !hostName.isEmpty()) {
		QPointer<CollabNetworkService> guard(this);
		QHostInfo::lookupHost(hostName, this,
			[this, guard, port, password](const QHostInfo& info) {
				if (!guard) {
					return;
				}
				QHostAddress resolved;
				for (const auto& candidate : info.addresses()) {
					if (candidate.protocol() == QAbstractSocket::IPv4Protocol) {
						resolved = candidate;
						break;
					}
					if (resolved.isNull()) {
						resolved = candidate;
					}
				}
				if (resolved.isNull()) {
					emit errorOccurred(QStringLiteral("Не удалось разрешить имя хоста (%1).")
						.arg(info.errorString()));
					return;
				}
				QString connectError;
				if (!connectTo(resolved, port, password, &connectError)) {
					emit errorOccurred(connectError);
				}
			});
		return true;
	}
	return connectTo(host, port, password, error);
}

QString CollabNetworkService::natMode() const {
	return d->readString(SystemOptions::kCollabNatMode,
		QString::fromLatin1(SystemOptions::kCollabNatModeOff)).trimmed().toLower();
}

bool CollabNetworkService::setNatMode(const QString& mode, QString* error) {
	if (error) {
		error->clear();
	}
	const QString normalized = mode.trimmed().toLower();
	if (normalized != QLatin1String(SystemOptions::kCollabNatModeOff)
		&& normalized != QLatin1String(SystemOptions::kCollabNatModeAuto)) {
		if (error) {
			*error = QStringLiteral("Режим NAT должен быть off или auto.");
		}
		return false;
	}
	if (!d->globalContext) {
		if (error) {
			*error = QStringLiteral("Нет глобального контекста.");
		}
		return false;
	}
	if (natMode() != normalized) {
		d->applying = true;
		d->globalContext->setVariable(optionName(SystemOptions::kCollabNatMode),
			normalized);
		d->applying = false;
	}
	d->applyNatMode();
	return true;
}

void CollabNetworkService::refreshNatMapping() {
	d->applyNatMode();
	d->refreshStun();
}

NatMappingInfo CollabNetworkService::natMapping() const {
	return d->natMapper ? d->natMapper->info() : NatMappingInfo{};
}

StunObservation CollabNetworkService::stunObservation() const {
	return d->stunClient ? d->stunClient->observation() : StunObservation{};
}

QString CollabNetworkService::manualExternalAddress() const {
	QString normalized;
	if (!normalizeExternalHostPort(d->readString(SystemOptions::kCollabExternalAddress,
		QString()), &normalized, nullptr)) {
		return QString();
	}
	return normalized;
}

bool CollabNetworkService::setManualExternalAddress(const QString& hostPort,
	QString* error) {
	if (error) {
		error->clear();
	}
	QString normalized;
	if (!normalizeExternalHostPort(hostPort, &normalized, error)) {
		return false;
	}
	if (!d->globalContext) {
		if (error) {
			*error = QStringLiteral("Нет глобального контекста.");
		}
		return false;
	}
	d->applying = true;
	d->globalContext->setVariable(optionName(SystemOptions::kCollabExternalAddress),
		normalized);
	d->applying = false;
	emit natStatusChanged();
	return true;
}

namespace {
QString endpointTextFor(const QHostAddress& address, quint16 port) {
	bool ipv4 = false;
	address.toIPv4Address(&ipv4);
	const QString ip = address.toString();
	if (!ipv4 && ip.contains(QLatin1Char(':'))) {
		return QStringLiteral("[%1]:%2").arg(ip).arg(port);
	}
	return QStringLiteral("%1:%2").arg(ip).arg(port);
}
} // namespace

QString CollabNetworkService::externalEndpointText() const {
	const QString manual = manualExternalAddress();
	if (!manual.isEmpty()) {
		return manual;
	}
	const auto mapping = natMapping();
	if (mapping.mapped && !mapping.externalAddress.isNull() && mapping.externalPort != 0) {
		return endpointTextFor(mapping.externalAddress, mapping.externalPort);
	}
	const StunObservation stun = stunObservation();
	if (stun.valid && !stun.address.isNull() && stun.port != 0) {
		return endpointTextFor(stun.address, stun.port);
	}
	return QString();
}

QString CollabNetworkService::natStatusText() const {
	const auto mapping = natMapping();
	const QString manual = manualExternalAddress();
	const StunObservation stun = stunObservation();
	const QString rawManual = d->readString(SystemOptions::kCollabExternalAddress,
		QString()).trimmed();
	QStringList lines;
	if (!rawManual.isEmpty() && manual.isEmpty()) {
		lines.append(QStringLiteral("Ручной внешний адрес некорректен: %1 (нужен host:port)")
			.arg(rawManual));
	}
	if (!manual.isEmpty()) {
		lines.append(QStringLiteral("Внешний адрес (вручную): %1").arg(manual));
	}
	if (mapping.mapped && mapping.externalPort != 0) {
		QString text = QStringLiteral("%1: %2").arg(mapping.method,
			endpointTextFor(mapping.externalAddress, mapping.externalPort));
		if (mapping.cgnatOrDoubleNat || mapping.status == QLatin1String("double-nat")) {
			text += QStringLiteral(" (возможен двойной NAT/CGNAT — используйте ICE)");
		}
		lines.append(text);
	}
	else if (stun.valid && manual.isEmpty()) {
		QString text = QStringLiteral("Внешний адрес по STUN (%1): %2")
			.arg(stun.server, endpointTextFor(stun.address, stun.port));
		if (isRunning() && localPort() != 0 && stun.port != localPort()) {
			text += QStringLiteral(" — внешний порт NAT для портов назначения отличается от локального; для прямого входа задайте host:port вручную");
		}
		lines.append(text);
	}

	if (!lines.isEmpty()) {
		return lines.join(QStringLiteral("; "));
	}
	if (natMode() != QLatin1String(SystemOptions::kCollabNatModeAuto)) {
		return QStringLiteral("Маппинг порта выключен. Задайте внешний адрес вручную, "
			"укажите collab.stunServers или включите режим auto.");
	}
	if (!isRunning()) {
		return QStringLiteral("Сеть выключена — маппинг порта выполняется при включённой сети.");
	}
	if (d->natMapper && d->natMapper->isBusy()) {
		return QStringLiteral("Открытие порта на роутере (UPnP / NAT-PMP)…");
	}
	if (!mapping.error.isEmpty()) {
		return QStringLiteral("Маппинг: %1 Для P2P используйте ICE custom signaling "
			"(укажите STUN в collab.stunServers или обменяйтесь кодом «ICE-код»).")
			.arg(mapping.error);
	}
	return QStringLiteral("Маппинг не активен — ICE custom signaling доступен");
}

bool CollabNetworkService::connectP2P(const QString& peerIdHex, QString* error) {
	if (error) {
		error->clear();
	}
	const PeerId peerId = normalizePeerId(peerIdHex.toLatin1());
	if (peerId.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Некорректный peerId для P2P-подключения.");
		}
		return false;
	}
#if defined(REDCOMPLEX_WITH_GNS)
	if (!isRunning() && !setEnabled(true, error)) {
		return false;
	}
	if (!d->gns || !isGnsTransportActive()) {
		if (error) {
			*error = QStringLiteral(
				"P2P ICE custom signaling доступен только на активном GNS-транспорте "
				"(при TCP используйте подключение к host:port комнаты).");
		}
		return false;
	}
	if (!d->gns->setP2PEnabled(true)) {
		if (error) {
			*error = QStringLiteral("Не удалось открыть P2P-listen сокет GNS.");
		}
		return false;
	}
	if (!d->gns->connectP2PByIdentity(peerId)) {
		if (error) {
			*error = QStringLiteral("Не удалось начать P2P-подключение к %1.").arg(peerIdHex);
		}
		return false;
	}
	emit connectionLog(QStringLiteral("p2p-connect: старт ICE custom signaling к %1")
		.arg(QString::fromLatin1(peerId)));
	return true;
#else
	if (error) {
		*error = QStringLiteral(
			"P2P ICE custom signaling недоступен: сборка без GNS (используйте TCP host:port комнаты).");
	}
	return false;
#endif
}

void CollabNetworkService::setManualSignalingEnabled(bool enabled) {
	if (d->manualSignaling == enabled) {
		return;
	}
	d->manualSignaling = enabled;
	if (!enabled) {
		d->manualOutbox.clear();
	}
#if defined(REDCOMPLEX_WITH_GNS)
	else if (d->gns && isRunning()) {
		d->gns->setP2PEnabled(true);
	}
#endif
}

bool CollabNetworkService::isManualSignalingEnabled() const {
	return d->manualSignaling;
}

QString CollabNetworkService::takeManualSignalCode() {
	if (!isGnsTransportActive()) {
		return QString();
	}
	if (d->manualOutbox.isEmpty()) {
		return QString();
	}
	const QJsonObject object{
		{ QStringLiteral("type"), QStringLiteral("rcsi1-manual") },
		{ QStringLiteral("v"), 1 },
		{ QStringLiteral("peer"), QString::fromLatin1(localPeerId()) },
		{ QStringLiteral("data"), QString::fromLatin1(
			P2pSignalCodec::encodeList(d->manualOutbox)) }
	};
	return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

bool CollabNetworkService::acceptManualSignalCode(const QString& code,
	QString* error) {
	if (!isGnsTransportActive()) {
		if (error) {
			*error = QStringLiteral(
				"Ручной обмен кодами RCSI1 доступен только на GNS-транспорте; "
				"при TCP подключайтесь по адресу host:port комнаты.");
		}
		return false;
	}
	QVector<QByteArray> packets;
	QString senderPeer;
	const QByteArray trimmedCode = code.trimmed().toUtf8();
	if (trimmedCode.startsWith('{')) {
		const QJsonDocument doc = QJsonDocument::fromJson(trimmedCode);
		const QJsonObject object = doc.object();
		if (object.value(QStringLiteral("type")).toString()
			!= QLatin1String("rcsi1-manual")) {
			if (error) {
				*error = QStringLiteral("Неизвестный формат кода сигналинга.");
			}
			return false;
		}
		senderPeer = object.value(QStringLiteral("peer")).toString();
		if (!P2pSignalCodec::decodeList(object.value(QStringLiteral("data")).toString(),
			&packets, error)) {
			return false;
		}
	}
	else if (!P2pSignalCodec::decodeList(code, &packets, error)) {
		return false;
	}
#if defined(REDCOMPLEX_WITH_GNS)
	if (!d->gns || !isRunning()) {
		if (error) {
			*error = QStringLiteral("GNS-транспорт не запущен.");
		}
		return false;
	}
	if (!d->gns->setP2PEnabled(true)) {
		if (error) {
			*error = QStringLiteral("Не удалось открыть P2P-listen сокет GNS.");
		}
		return false;
	}
	d->manualSignaling = true;
	const PeerId normalizedSender = normalizePeerId(senderPeer.toLatin1());
	int accepted = 0;
	for (const auto& packet : packets) {
		if (d->gns->receiveCustomSignal(normalizedSender, packet)) {
			++accepted;
		}
	}
	if (accepted == 0) {
		if (error) {
			*error = QStringLiteral("GNS отклонил все пакеты кода (вероятно, этот код уже обработан или устарел).");
		}
		return false;
	}
	return true;
#else
	return false;
#endif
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
	if (!d->e2eSession->addPeer(session)) {
		emit errorOccurred(QStringLiteral(
			"Пир %1 не поддерживает обязательное E2E-шифрование.")
			.arg(session.displayName));
		if (d->transport) {
			d->transport->disconnect(session.id, DisconnectReason::ProtocolError);
		}
		return;
	}
	emit peerConnected(session);
	emit connectionLog(QStringLiteral("peer %1 подключён (E2E)")
		.arg(session.displayName));
	emit peersChanged();
	emit statusChanged();
}

void CollabNetworkService::onPeerDisconnected(const PeerId& peer,
	DisconnectReason reason) {
	d->e2eSession->removePeer(peer);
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
	const auto body = d->e2eSession->decryptIncoming(peer, channel, payload);
	if (!body) {
		return;
	}
	if (!d->handleSignalEnvelope(peer, channel, *body)) {
		emit messageReceived(peer, channel, *body);
	}
}

void CollabNetworkService::onTransportError(const QString& context,
	const QString& message) {
	emit connectionLog(QStringLiteral("transport %1: %2").arg(context, message));
	emit transportError(context, message);
	emit errorOccurred(context.isEmpty() ? message
		: QStringLiteral("%1: %2").arg(context, message));
}
