#pragma once
#include "Libs/Net/i_peer_transport.h"
#include "Libs/Net/session/peer_connection.h"

#include <QHash>
#include <QObject>

#include <functional>
#include <memory>

#include <steam/steamnetworkingsockets.h>

class LanDiscovery;

/// Транспорт GNS: прямой ConnectByIPAddress для LAN и P2P/ICE через
/// custom signaling для интернета. Рукопожатие и каналы выше уровня те же.
/// Valve SDR в standalone-сборке не используется; fallback-релей задаётся
/// только явно (TURN или отдельный релей вызывающей стороны).
class GnsPeerTransport final : public QObject,
	public IPeerTransport,
	public PeerConnectionHost {
public:
	explicit GnsPeerTransport(QObject* parent = nullptr);
	~GnsPeerTransport() override;

	bool start(const TransportConfig& config) override;
	void stop() override;
	bool isRunning() const override;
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

	quint16 localPort() const override;
	int relayedConnectionCount() const;
	quint16 p2pVirtualPort() const;
	bool isP2PListening() const;

	/// Подключение по GNS-идентичности пира через ICE custom signaling.
	bool connectP2PByIdentity(const PeerId& peerId, const QString& roomPassword = {});
	bool setP2PEnabled(bool enabled);
	void setStunServers(const QString& servers);
	/// Передача входящего кадра custom signaling, полученного от peerId.
	bool receiveCustomSignal(const PeerId& senderPeer, const QByteArray& packet);
	/// Исходящие сигнальные кадры GNS; вызывается в GUI-потоке транспорта.
	void setCustomSignalCallback(
		std::function<void(const PeerId&, const QByteArray&)> callback);
	void notifyCustomSignalPacket(const PeerId& remotePeer,
		const QByteArray& packet);
	std::shared_ptr<bool> customSignalAliveToken() const;

	// Вызываются рантаймом GNS.
	bool acceptIncoming(HSteamNetConnection connection);
	void createIncoming(HSteamNetConnection connection);

	void onPeerConnected(PeerConnection& connection,
		const HandshakeMessage& remote) override;
	void onPeerDisconnected(PeerConnection& connection,
		DisconnectReason reason) override;
	void onConnectionMessage(PeerConnection& connection, ChannelId channel,
		const QByteArray& payload) override;
	void onConnectionError(PeerConnection& connection, const QString& error) override;

private:
	void startDiscovery();
	void cleanupClosedLater();
	bool ensureP2PListenSocket();
	void applyIceConfig();

	TransportConfig config;
	std::shared_ptr<bool> aliveToken;
	std::function<void(const PeerId&, const QByteArray&)> customSignalCallback;
	bool running = false;
	bool discoveryEnabled = true;
	PeerId localId;
	HSteamListenSocket listenSocket = k_HSteamListenSocket_Invalid;
	HSteamListenSocket p2pListenSocket = k_HSteamListenSocket_Invalid;
	quint16 port = 0;
	IPeerTransportListener* listener = nullptr;
	std::unique_ptr<LanDiscovery> discovery;

	QHash<PeerId, std::shared_ptr<PeerConnection>> connections;
	QHash<HSteamNetConnection, std::shared_ptr<PeerConnection>> pending;
};
