#pragma once
#include "Libs/Net/i_peer_transport.h"
#include "Libs/Net/session/peer_connection.h"

#include <QHash>
#include <QObject>

#include <memory>

#include <steam/steamnetworkingsockets.h>

class LanDiscovery;

/// Транспорт GNS: прямой ConnectByIPAddress для LAN и ConnectP2P для интернета.
///
/// В P2P-режиме GNS сам выполняет ICE (STUN/TURN) и при неудаче уходит в
/// SDR-релей; рукопожатие и каналы остаются теми же.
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
	quint16 p2pVirtualPort() const;
	bool isP2PListening() const;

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

	TransportConfig config;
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
