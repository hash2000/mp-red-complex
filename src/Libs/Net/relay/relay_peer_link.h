#pragma once
#include "Libs/Net/link/i_peer_link.h"
#include "Libs/Net/net_types.h"

#include <QByteArray>

class RelayTransport;

/// IPeerLink поверх мультиплексированного TCP-соединения с RelayServer.
class RelayPeerLink final : public IPeerLink {
public:
	RelayPeerLink(RelayTransport* transport, const PeerId& peer);
	~RelayPeerLink() override;

	void setReceiver(IPeerLinkReceiver* receiver) override;
	SendStatus send(const QByteArray& data,
		Reliability reliability = Reliability::ReliableOrdered) override;
	void close() override;
	bool isOpen() const override;
	qint64 pendingBytes() const override { return pending.size(); }

	void setConnected();
	void notifyClosed();
	void deliver(const QByteArray& data);

	const PeerId& peerId() const;

private:
	RelayTransport* transport = nullptr;
	PeerId peer;
	IPeerLinkReceiver* receiver = nullptr;
	bool open = true;
	bool connected = false;
	QByteArray pending;
};
