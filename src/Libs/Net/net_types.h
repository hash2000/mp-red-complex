#pragma once
#include "Libs/Identity/identity.h"

#include <QByteArray>
#include <QHostAddress>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <functional>

using PeerId = QByteArray;   ///< 16 байт отпечатка ключа подписи, hex
using ChannelId = quint16;

/// Канонический PeerId — 32 строчных ASCII hex-символа. Принимает также
/// строку повторного hex (64 символа) от старых вызовов с лишним toHex().
inline PeerId normalizePeerId(const QByteArray& value) {
	QByteArray trimmed = value.trimmed().toLower();
	if (trimmed.size() == 64) {
		trimmed = QByteArray::fromHex(trimmed).toLower();
	}
	if (trimmed.size() != 32) {
		return {};
	}
	for (const char c : trimmed) {
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
			return {};
		}
	}
	return trimmed;
}

inline PeerId peerIdFromHexString(const QString& value) {
	return normalizePeerId(value.toLatin1());
}

enum class PeerRole { Host, Guest };

enum class Reliability {
	Unreliable,
	UnreliableOrdered,
	Reliable,
	ReliableOrdered,
};

enum class SendStatus {
	Ok,
	Backpressure,
	TooLarge,
	ChannelClosed,
	PeerGone,
};

enum class DisconnectReason {
	LocalRequest,
	RemoteRequest,
	Timeout,
	HandshakeFailed,
	TransportError,
	ProtocolError,
};

struct PeerInfo {
	PeerId id;
	QString displayName;
	QHostAddress address;
	quint16 port = 0;
	QByteArray appId;
	QString version;
};

struct ChannelSpec {
	ChannelId id = 0;
	QString name;
	Reliability defaultReliability = Reliability::ReliableOrdered;
	quint32 maxPayloadBytes = 256 * 1024;
};

struct PeerSessionInfo {
	PeerId id;
	QString displayName;
	PeerRole role = PeerRole::Guest;
	QStringList features;
	qint64 rttMs = 0;
	qint64 connectedAtMs = 0;
	IdentityCard identity;
	QHostAddress address;         ///< удалённый адрес сессии (если известен)
	quint16 port = 0;             ///< удалённый порт сессии (если известен)
};

struct TransportStats {
	qint64 bytesSent = 0;
	qint64 bytesReceived = 0;
	qint64 messagesSent = 0;
	qint64 messagesReceived = 0;
	qint64 messagesDropped = 0;
	int peers = 0;
};

struct ChannelStats {
	qint64 messagesSent = 0;
	qint64 messagesReceived = 0;
	qint64 bytesSent = 0;
	qint64 bytesReceived = 0;
	qint64 messagesDropped = 0;
	QString lastError;
};

/// Параметры транспорта.
struct TransportConfig {
	QByteArray appId;               ///< "redcomplex.tools" | "redcomplex.game.looter"
	QString displayName;
	PeerRole role = PeerRole::Host;
	quint16 listenPort = 0;         ///< 0 — выбрать свободный
	/// В GNS задаёт начальное объявление себя в LAN (см. setLanDiscoveryEnabled).
	bool lanDiscovery = true;
	/// Объявлять себя в multicast-обнаружении. Клиенты без сервисов
	/// прослушивают сеть, но не обязаны быть видимыми.
	bool discoveryAnnounce = true;
	QByteArray roomPassword;        ///< пусто — без пароля комнаты
	QVector<ChannelSpec> channels;
	QStringList features;           ///< "doc.text", "media.voice", ...
	QVariantMap capabilities;       ///< кодеки, битрейт и т.п.
	quint32 maxPeers = 16;
	QString appVersion;

	/// Обнаружение в локальной сети.
	QHostAddress discoveryGroup = QHostAddress(QStringLiteral("239.255.77.77"));
	quint16 discoveryPort = 48610;
	int discoveryIntervalMs = 2000;
	int discoveryTimeoutMs = 6000;

	/// Интернет: P2P через GNS (ICE/STUN/TURN и SDR-релей).
	/// Идентичность GNS выводится из peerId; P2P-listen использует virtual port.
	bool enableP2P = false;
	quint16 p2pVirtualPort = 0;
	/// Список STUN-серверов через запятую (host:port) для GNS ICE.
	/// По умолчанию пусто — GNS не ходит на внешний STUN без явной настройки.
	QString stunServers;

	/// Резервный TCP-релей (RelayTransport/RelayServer).
	QHostAddress relayAddress = QHostAddress::LocalHost;
	quint16 relayPort = 0;

	/// Публичная карточка пользователя (см. Libs/Identity).
	IdentityCard identity;

	/// Подпись транскрипта рукопожатия ключом пользователя. Ключи остаются
	/// у вызывающей стороны; транспорт получает только функцию.
	std::function<QByteArray(const QByteArray&)> signTranscript;

	/// Таймауты; вынесены в конфигурацию, чтобы тесты не ждали секундами.
	int handshakeTimeoutMs = 5000;
	int pingIntervalMs = 2000;
	int idleTimeoutMs = 15000;
};
