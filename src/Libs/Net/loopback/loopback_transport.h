#pragma once
#include "Libs/Net/i_peer_transport.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/session/peer_connection.h"

#include <QHash>
#include <QObject>

#include <memory>

/// In-memory транспорт: тот же контракт и рукопожатие, что у GNS-адаптера,
/// но байты ходят через event loop внутри процесса. Используется в тестах и
/// как эталон поведения при разработке сетевого слоя.
class LoopbackTransport final : public QObject,
	public IPeerTransport,
	public PeerConnectionHost {
public:
	explicit LoopbackTransport(LoopbackNetwork* network, QObject* parent = nullptr);
	~LoopbackTransport() override;

	bool start(const TransportConfig& config) override;
	void stop() override;
	bool isRunning() const override;
	quint16 localPort() const override;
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

	PeerInfo peerInfo() const;
	const TransportConfig& transportConfig() const;

	void onPeerConnected(PeerConnection& connection,
		const HandshakeMessage& remote) override;
	void onPeerDisconnected(PeerConnection& connection,
		DisconnectReason reason) override;
	void onConnectionMessage(PeerConnection& connection, ChannelId channel,
		const QByteArray& payload) override;
	void onConnectionError(PeerConnection& connection, const QString& error) override;

private:
	void removeConnectionLater(const PeerId& peer);

	LoopbackNetwork* network = nullptr;
	TransportConfig config;
	bool running = false;
	bool discoveryEnabled = true;
	PeerId localId;
	quint16 port = 0;
	IPeerTransportListener* listener = nullptr;
	QHash<PeerId, std::shared_ptr<PeerConnection>> connections;
};
