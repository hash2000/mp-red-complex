#include "Libs/Net/relay/relay_peer_link.h"
#include "Libs/Net/relay/relay_transport.h"

namespace {

constexpr int kMaxPendingBytes = 1024 * 1024;

} // namespace

RelayPeerLink::RelayPeerLink(RelayTransport* transport, const PeerId& peer)
	: transport(transport)
	, peer(peer) {
}

RelayPeerLink::~RelayPeerLink() {
	if (transport) {
		transport->removeLink(peer);
	}
}

void RelayPeerLink::setReceiver(IPeerLinkReceiver* newReceiver) {
	receiver = newReceiver;
}

SendStatus RelayPeerLink::send(const QByteArray& data, Reliability reliability) {
	// RelayPeerLink ходит поверх TCP-потока: канал передачи сам надёжен.
	Q_UNUSED(reliability);
	if (!open) {
		return SendStatus::ChannelClosed;
	}
	if (!connected) {
		if (pending.size() + data.size() > kMaxPendingBytes) {
			return SendStatus::Backpressure;
		}
		pending.append(data);
		return SendStatus::Ok;
	}
	if (!transport) {
		return SendStatus::ChannelClosed;
	}
	transport->sendData(peer, data);
	return SendStatus::Ok;
}

void RelayPeerLink::close() {
	if (!open) {
		return;
	}
	open = false;
	connected = false;
	pending.clear();
	if (transport) {
		transport->sendClose(peer);
		transport->removeLink(peer);
	}
}

bool RelayPeerLink::isOpen() const {
	return open;
}

void RelayPeerLink::setConnected() {
	connected = true;
	if (pending.isEmpty()) {
		return;
	}
	const auto data = pending;
	pending.clear();
	if (transport) {
		transport->sendData(peer, data);
	}
}

void RelayPeerLink::notifyClosed() {
	if (!open) {
		return;
	}
	open = false;
	connected = false;
	pending.clear();
	if (transport) {
		transport->removeLink(peer);
	}
	if (receiver) {
		receiver->onLinkClosed();
	}
}

void RelayPeerLink::deliver(const QByteArray& data) {
	if (!open || !receiver) {
		return;
	}
	receiver->onLinkData(data);
}

const PeerId& RelayPeerLink::peerId() const {
	return peer;
}
