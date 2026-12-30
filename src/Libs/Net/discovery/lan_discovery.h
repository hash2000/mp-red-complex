#pragma once
#include "Libs/Net/net_types.h"

#include <QByteArray>
#include <QHash>
#include <QNetworkDatagram>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUdpSocket>

#include <functional>

/// Настройки мультикаст-обнаружения.
struct LanDiscoveryConfig {
	QByteArray appId;
	PeerId peerId;
	QString displayName;
	QString appVersion;
	quint16 listenPort = 0;
	bool announce = true;

	QHostAddress group = QHostAddress(QStringLiteral("239.255.77.77"));
	quint16 port = 48610;

	int announceIntervalMs = 2000;
	int peerTimeoutMs = 6000;

	std::function<void(const PeerInfo&)> onPeerDiscovered;
	std::function<void(const PeerId&)> onPeerLost;
	std::function<void(const QString&)> onError;
};

/// UDP-мультикаст-обнаружение пиров в локальной сети.
///
/// Маяк — `RCD1` + JSON с публичными данными: appId, peerId, имя, порт GNS,
/// версия. Пароль комнаты и карточка идентичности по сети не рассылаются:
/// карточка проверяется уже в рукопожатии.
class LanDiscovery final : public QObject {
public:
	explicit LanDiscovery(QObject* parent = nullptr);
	~LanDiscovery() override;

	bool start(const LanDiscoveryConfig& config, QString* error = nullptr);
	void stop();
	bool isRunning() const;

	QVector<PeerInfo> peers() const;
	void announceNow();
	/// Включить/выключить только отправку своих маяков; приём чужих продолжается.
	void setAnnounceEnabled(bool enabled);
	bool isAnnounceEnabled() const;

private:
	void readPendingDatagrams();
	void announce();
	void expirePeers();
	void handleDatagram(const QNetworkDatagram& datagram);
	QByteArray buildBeacon() const;
	bool joinMulticastGroup(QString* error);

	LanDiscoveryConfig config;
	QUdpSocket socket;
	QTimer announceTimer;
	QTimer expireTimer;
	bool running = false;

	struct Entry {
		PeerInfo info;
		qint64 lastSeenMs = 0;
	};
	QHash<PeerId, Entry> knownPeers;
};
