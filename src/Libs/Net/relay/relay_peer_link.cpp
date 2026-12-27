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

bool RelayPeerLink::send(const QByteArray& data) {
	if (!open) {
		return false;
	}
	if (!connected) {
		if (pending.size() + data.size() > kMaxPendingBytes) {
			return false;
		}
		pending.append(data);
		return true;
	}
	if (!transport) {
		return false;
	}
	transport->sendData(peer, data);
	return true;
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
