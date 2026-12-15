#pragma once
#include "Libs/Net/i_peer_transport.h"
#include "Libs/Net/session/peer_connection.h"

#include <QHash>
#include <QObject>
#include <QTcpSocket>

#include <memory>

class RelayPeerLink;
struct RelayFrame;

/// Транспорт через RelayServer (TCP).
///
/// Релей — резервный путь для интернета, когда прямой адрес, ICE или SDR
/// недоступны. Он не хранит содержимое: сервер видит только peerId, appId и
/// пересылаемые кадры. Рукопожатие и каналы те же, что у GNS/loopback.
class RelayTransport final : public QObject,
	public IPeerTransport,
	public PeerConnectionHost {
public:
	explicit RelayTransport(QObject* parent = nullptr);
	~RelayTransport() override;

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

	bool isRegistered() const;
	quint16 relayPort() const;

	// Для RelayPeerLink.
	void sendData(const PeerId& peer, const QByteArray& data);
	void sendClose(const PeerId& peer);
	void removeLink(const PeerId& peer);

	void onPeerConnected(PeerConnection& connection,
		const HandshakeMessage& remote) override;
	void onPeerDisconnected(PeerConnection& connection,
		DisconnectReason reason) override;
	void onConnectionMessage(PeerConnection& connection, ChannelId channel,
		const QByteArray& payload) override;
	void onConnectionError(PeerConnection& connection, const QString& error) override;

private:
	void handleSocketConnected();
	void handleSocketDisconnected();
	void readSocket();
	void handleFrame(const RelayFrame& frame);
	void sendFrame(const RelayFrame& frame);
	void createSession(const PeerId& peer, PeerRole role, bool initiator,
		const QByteArray& roomPassword = {});
	void cleanupClosedLater();
	void failAll(const QString& error);

	TransportConfig config;
	bool started = false;
	bool registered = false;
	PeerId localId;
	QTcpSocket socket;
	QByteArray buffer;
	IPeerTransportListener* listener = nullptr;
	QHash<PeerId, std::shared_ptr<PeerConnection>> connections;
	QHash<PeerId, RelayPeerLink*> links;
};
