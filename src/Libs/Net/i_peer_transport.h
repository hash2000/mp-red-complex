#pragma once
#include "Libs/Net/net_types.h"

class IPeerChannel;
class IPeerTransportListener;

/// Транспорт пиров. Для локальной сети — обнаружение и прямое подключение;
/// для интернета позже появится подключение по идентичности с сигналингом.
class IPeerTransport {
public:
	virtual ~IPeerTransport() = default;

	virtual bool start(const TransportConfig& config) = 0;
	virtual void stop() = 0;
	virtual bool isRunning() const = 0;
	/// Фактический порт прослушивания узла; 0 — не слушает или неизвестен.
	virtual quint16 localPort() const = 0;

	/// Отпечаток ключа подписи локального пользователя.
	virtual PeerId localPeerId() const = 0;

	/// GNS: включает/выключает объявление себя маяком в LAN; приём чужих маяков
	/// при запущенном транспорте продолжается. Loopback/TCP — прежний смысл.
	virtual void setLanDiscoveryEnabled(bool enabled) = 0;
	virtual QVector<PeerInfo> discoveredPeers() const = 0;

	virtual bool connectTo(const PeerInfo& peer, const QString& roomPassword = {}) = 0;
	virtual void disconnect(const PeerId& peer, DisconnectReason reason) = 0;
	virtual QVector<PeerSessionInfo> peers() const = 0;

	virtual IPeerChannel* channel(const PeerId& peer, ChannelId id) = 0;
	virtual const IPeerChannel* channel(const PeerId& peer, ChannelId id) const = 0;

	virtual void setListener(IPeerTransportListener* listener) = 0;
	virtual TransportStats stats() const = 0;
};
