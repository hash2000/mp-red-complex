#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/loopback/loopback_transport.h"

quint16 LoopbackNetwork::nextPort() {
	return port++;
}

void LoopbackNetwork::add(LoopbackTransport* transport) {
	if (transport && !members.contains(transport)) {
		members.append(transport);
	}
}

void LoopbackNetwork::remove(LoopbackTransport* transport) {
	members.removeAll(transport);
}

QVector<LoopbackTransport*> LoopbackNetwork::transports() const {
	return members;
}

LoopbackTransport* LoopbackNetwork::find(const PeerId& peerId) const {
	for (auto* transport : members) {
		if (transport && transport->localPeerId() == peerId) {
			return transport;
		}
	}
	return nullptr;
}
