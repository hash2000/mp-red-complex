#pragma once
#include "Libs/Net/net_types.h"

/// Колбэки транспорта. Вызываются в потоке транспорта; потребитель обязан
/// маршалить в свой поток (в GUI — через QMetaObject::invokeMethod).
class IPeerTransportListener {
public:
	virtual ~IPeerTransportListener() = default;

	virtual void onPeerDiscovered(const PeerInfo& peer) { Q_UNUSED(peer); }
	virtual void onPeerLost(const PeerId& peer) { Q_UNUSED(peer); }
	virtual void onPeerConnected(const PeerSessionInfo& session) { Q_UNUSED(session); }
	virtual void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) {
		Q_UNUSED(peer);
		Q_UNUSED(reason);
	}
	virtual void onChannelOpened(const PeerId& peer, const ChannelSpec& channel) {
		Q_UNUSED(peer);
		Q_UNUSED(channel);
	}
	virtual void onMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload) = 0;
	virtual void onTransportError(const QString& context, const QString& message) {
		Q_UNUSED(context);
		Q_UNUSED(message);
	}
};
