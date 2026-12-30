#include "Libs/Net/discovery/lan_discovery.h"

#include <QDateTime>
#include <QNetworkInterface>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkDatagram>
#include <QRegularExpression>

namespace {

constexpr char kBeaconMagic[] = "RCD1";
constexpr int kBeaconMagicSize = 4;
constexpr int kMaxBeaconSize = 2048;
constexpr int kMaxDisplayName = 128;
constexpr int kMaxVersion = 64;

const QRegularExpression& peerIdPattern() {
	static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{32}$"));
	return pattern;
}

} // namespace

LanDiscovery::LanDiscovery(QObject* parent)
	: QObject(parent) {
	QObject::connect(&socket, &QUdpSocket::readyRead, this,
		[this] { readPendingDatagrams(); });
	QObject::connect(&announceTimer, &QTimer::timeout, this, [this] { announce(); });
	QObject::connect(&expireTimer, &QTimer::timeout, this, [this] { expirePeers(); });
}

LanDiscovery::~LanDiscovery() {
	stop();
}

bool LanDiscovery::start(const LanDiscoveryConfig& newConfig, QString* error) {
	if (running) {
		stop();
	}

	config = newConfig;
	config.appId = config.appId.trimmed();
	config.displayName = config.displayName.left(kMaxDisplayName);
	config.appVersion = config.appVersion.left(kMaxVersion);

	if (config.appId.isEmpty() || config.peerId.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не заданы appId или peerId для обнаружения.");
		}
		return false;
	}
	if (config.listenPort == 0) {
		if (error) {
			*error = QStringLiteral("Не задан порт транспорта для обнаружения.");
		}
		return false;
	}
	if (config.port == 0 || config.group.isNull()) {
		if (error) {
			*error = QStringLiteral("Не заданы группа или порт обнаружения.");
		}
		return false;
	}

	const auto bindMode = QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint;
	if (!socket.bind(QHostAddress::AnyIPv4, config.port, bindMode)) {
		if (error) {
			*error = QStringLiteral("Не удалось занять UDP-порт %1: %2")
				.arg(config.port)
				.arg(socket.errorString());
		}
		return false;
	}

	socket.setSocketOption(QAbstractSocket::MulticastTtlOption, 1);
	socket.setSocketOption(QAbstractSocket::MulticastLoopbackOption, 1);

	if (!joinMulticastGroup(error)) {
		socket.close();
		return false;
	}

	knownPeers.clear();
	running = true;

	announceTimer.setInterval(qMax(100, config.announceIntervalMs));
	announceTimer.start();
	expireTimer.setInterval(qMax(200, config.peerTimeoutMs / 3));
	expireTimer.start();

	announceNow();
	return true;
}

void LanDiscovery::stop() {
	if (!running) {
		return;
	}

	running = false;
	announceTimer.stop();
	expireTimer.stop();
	socket.close();
	knownPeers.clear();
}

bool LanDiscovery::isRunning() const {
	return running;
}

QVector<PeerInfo> LanDiscovery::peers() const {
	QVector<PeerInfo> result;
	result.reserve(knownPeers.size());
	for (const auto& entry : knownPeers) {
		result.append(entry.info);
	}
	return result;
}

void LanDiscovery::announceNow() {
	if (running) {
		announce();
	}
}

void LanDiscovery::setAnnounceEnabled(bool enabled) {
	if (config.announce == enabled) {
		return;
	}
	config.announce = enabled;
	if (running && enabled) {
		announceNow();
	}
}

bool LanDiscovery::isAnnounceEnabled() const {
	return config.announce;
}

void LanDiscovery::readPendingDatagrams() {
	while (socket.hasPendingDatagrams()) {
		const auto datagram = socket.receiveDatagram(kMaxBeaconSize);
		if (datagram.isValid()) {
			handleDatagram(datagram);
		}
	}
}

void LanDiscovery::announce() {
	if (!running || !config.announce) {
		return;
	}

	const auto beacon = buildBeacon();
	// Шлём и multicast (масштабируется между сегментами с мультикастом), и широковещательный
	// UDP-пакет (проходит там, где multicast маршрутизируется в чужой/неактивный интерфейс).
	const qint64 mcSent = socket.writeDatagram(beacon, config.group, config.port);
	const qint64 bcSent = socket.writeDatagram(beacon,
		QHostAddress::Broadcast, config.port);
	if (mcSent < 0 && bcSent < 0 && config.onError) {
		config.onError(QStringLiteral("Не удалось отправить маяк: %1")
			.arg(socket.errorString()));
	}
}

void LanDiscovery::expirePeers() {
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	QVector<PeerId> expired;
	for (auto it = knownPeers.begin(); it != knownPeers.end();) {
		if (now - it.value().lastSeenMs > config.peerTimeoutMs) {
			expired.append(it.key());
			it = knownPeers.erase(it);
		}
		else {
			++it;
		}
	}

	if (config.onPeerLost) {
		for (const auto& peer : expired) {
			config.onPeerLost(peer);
		}
	}
}

void LanDiscovery::handleDatagram(const QNetworkDatagram& datagram) {
	const auto data = datagram.data();
	if (data.size() <= kBeaconMagicSize || data.size() > kMaxBeaconSize) {
		return;
	}
	if (data.left(kBeaconMagicSize) != QByteArray(kBeaconMagic, kBeaconMagicSize)) {
		return;
	}

	const auto document = QJsonDocument::fromJson(data.mid(kBeaconMagicSize));
	if (!document.isObject()) {
		return;
	}
	const auto object = document.object();

	if (object.value(QStringLiteral("app")).toString().toUtf8() != config.appId) {
		return;
	}

	const auto peerId = object.value(QStringLiteral("peer")).toString().toLatin1();
	if (peerId == config.peerId || !peerIdPattern().match(QString::fromLatin1(peerId)).hasMatch()) {
		return;
	}

	const int port = object.value(QStringLiteral("port")).toInt();
	if (port <= 0 || port > 65535) {
		return;
	}

	bool ipv4Ok = false;
	const quint32 ipv4 = datagram.senderAddress().toIPv4Address(&ipv4Ok);
	if (!ipv4Ok) {
		return;
	}
	// APIPA/link-local (169.254.*) с неактивных виртуальных интерфейсов не даёт рабочего пира.
	if (datagram.senderAddress().isInSubnet(
		QHostAddress(QStringLiteral("169.254.0.0")), 16)) {
		return;
	}

	PeerInfo info;
	info.id = peerId;
	info.displayName = object.value(QStringLiteral("name")).toString().left(kMaxDisplayName);
	info.address = QHostAddress(ipv4);
	info.port = static_cast<quint16>(port);
	info.appId = config.appId;
	info.version = object.value(QStringLiteral("version")).toString().left(kMaxVersion);

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const auto it = knownPeers.find(peerId);
	const bool isNew = it == knownPeers.end();

	if (isNew) {
		knownPeers.insert(peerId, { info, now });
		if (config.onPeerDiscovered) {
			config.onPeerDiscovered(info);
		}
		return;
	}

	const bool changed = it.value().info.displayName != info.displayName
		|| it.value().info.address != info.address
		|| it.value().info.port != info.port
		|| it.value().info.version != info.version;
	it.value().info = info;
	it.value().lastSeenMs = now;
	if (changed && config.onPeerDiscovered) {
		config.onPeerDiscovered(info);
	}
}

QByteArray LanDiscovery::buildBeacon() const {
	QJsonObject object;
	object.insert(QStringLiteral("app"), QString::fromUtf8(config.appId));
	object.insert(QStringLiteral("peer"), QString::fromLatin1(config.peerId));
	object.insert(QStringLiteral("name"), config.displayName);
	object.insert(QStringLiteral("port"), static_cast<int>(config.listenPort));
	object.insert(QStringLiteral("version"), config.appVersion);

	return QByteArray(kBeaconMagic, kBeaconMagicSize)
		+ QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool LanDiscovery::joinMulticastGroup(QString* error) {
	// На машине с несколькими виртуальными интерфейсами (VPN/Wi-Fi Direct/APIPA)
	// дефолтная группа вступает и отправляется в неправильный интерфейс. Вступаем
	// на всех поднятых интерфейсах с рабочим IPv4 и выбираем интерфейс с настоящим
	// приватным/сетевым адресом для исходящего multicast.
	QVector<QNetworkInterface> candidates;
	for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
		const auto flags = iface.flags();
		if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning)
			|| (flags & QNetworkInterface::IsLoopBack)) {
			continue;
		}
		bool hasGoodIpv4 = false;
		for (const auto& entry : iface.addressEntries()) {
			const QHostAddress addr = entry.ip();
			if (addr.protocol() == QAbstractSocket::IPv4Protocol && !addr.isLoopback()
				&& !addr.isInSubnet(QHostAddress(QStringLiteral("169.254.0.0")), 16)) {
				hasGoodIpv4 = true;
				break;
			}
		}
		if (hasGoodIpv4) {
			candidates.append(iface);
		}
	}

	bool joinedAny = false;
	for (const QNetworkInterface& iface : candidates) {
		if (socket.joinMulticastGroup(config.group, iface)) {
			joinedAny = true;
		}
	}
	if (!joinedAny && !candidates.isEmpty()) {
		// Fallback: хотя бы один явный интерфейс, если иной способ не сработал.
		if (!socket.joinMulticastGroup(config.group)) {
			if (error) {
				*error = QStringLiteral("Не удалось войти в группу %1: %2")
					.arg(config.group.toString(), socket.errorString());
			}
			return false;
		}
		joinedAny = true;
	}
	if (!candidates.isEmpty()) {
		socket.setMulticastInterface(candidates.first());
	}
	return true;
}
