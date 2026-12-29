#pragma once
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Net/link/i_peer_link.h"
#include "Libs/Net/net_types.h"
#include "Libs/Net/protocol/handshake.h"
#include "Libs/Net/protocol/handshake_frame.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

#include <memory>

class PeerChannel;
class PeerConnection;

/// Владелец соединения: транспорт получает события и отдаёт их слушателю.
class PeerConnectionHost {
public:
	virtual ~PeerConnectionHost() = default;

	virtual void onPeerConnected(PeerConnection& connection,
		const HandshakeMessage& remote) = 0;
	virtual void onPeerDisconnected(PeerConnection& connection,
		DisconnectReason reason) = 0;
	virtual void onConnectionMessage(PeerConnection& connection, ChannelId channel,
		const QByteArray& payload) = 0;
	virtual void onConnectionError(PeerConnection& connection,
		const QString& error) = 0;
};

/// Одно соединение с пиром: рукопожатие, каналы, ping и таймауты.
class PeerConnection : public QObject, public IPeerLinkReceiver {
	Q_OBJECT

public:
	PeerConnection(TransportConfig config, PeerConnectionHost* host,
		QObject* parent = nullptr);
	~PeerConnection() override;

	void setLink(std::unique_ptr<IPeerLink> link);
	IPeerLink* link() const;

	void startInitiator();
	void startResponder();
	void disconnect(DisconnectReason reason);
	bool isInitiator() const;

	bool isConnected() const;
	PeerId peerId() const;
	PeerSessionInfo session() const;
	const HandshakeMessage& remoteHandshake() const;
	const QVector<ChannelSpec>& negotiatedChannels() const;
	const QStringList& negotiatedFeatures() const;

	IPeerChannel* channel(ChannelId id) const;
	SendStatus send(ChannelId id, const QByteArray& payload, Reliability reliability);
	qint64 pendingBytes() const;
	TransportStats stats() const;

	void onLinkData(const QByteArray& data) override;
	void onLinkClosed() override;

private:
	void startTimers();
	void stopTimers();
	void handleFrame(const HandshakeFrame& frame);
	void handleHello(const HandshakeFrame& frame);
	void handleHelloAck(const HandshakeFrame& frame);
	void handleChannelData(const QByteArray& body);
	void markConnected(const HandshakeMessage& remote);
	void failHandshake(const QString& error, DisconnectReason reason);
	SendStatus sendFrame(FrameType type, const QByteArray& body,
		Reliability reliability = Reliability::ReliableOrdered);
	void sendError(const QString& code, const QString& message);
	void noteActivity();
	PeerChannel* createChannel(const ChannelSpec& spec);

	TransportConfig config;
	PeerConnectionHost* host = nullptr;

	std::unique_ptr<IPeerLink> peerLink;
	QByteArray receiveBuffer;

	enum class State { Idle, Handshaking, Connected, Closed };
	State state = State::Idle;
	bool notified = false;
	bool localClose = false;
	bool initiator = false;

	QString sessionId;
	QByteArray localNonce;
	HandshakeMessage localHandshake;
	HandshakeMessage remoteMessage;
	QVector<ChannelSpec> channelSpecs;
	QStringList features;
	QHash<ChannelId, std::shared_ptr<PeerChannel>> channels;

	QTimer handshakeTimer;
	QTimer pingTimer;
	QElapsedTimer activityTimer;
	qint64 lastPingMs = 0;
	qint64 rttMs = 0;
	qint64 connectedAtMs = 0;

	PeerId remotePeerId;
};
