#include "Libs/Net/gns/gns_peer_link.h"
#include "Libs/Net/gns/gns_runtime.h"

#include <steam/steamnetworkingtypes.h>

namespace {

constexpr int kMaxPendingBytes = 1024 * 1024;

} // namespace

GnsPeerLink::GnsPeerLink(HSteamNetConnection connection, GnsPeerTransport* transport)
	: connection(connection)
	, transport(transport) {
	GnsRuntime::instance().registerLink(connection, this);
}

GnsPeerLink::~GnsPeerLink() {
	GnsRuntime::instance().unregisterLink(connection);

	if (open && connection != k_HSteamNetConnection_Invalid) {
		close();
	}
}

void GnsPeerLink::setReceiver(IPeerLinkReceiver* newReceiver) {
	receiver = newReceiver;
}

void GnsPeerLink::send(const QByteArray& data) {
	if (!open) {
		return;
	}

	if (!connected) {
		if (pending.size() + data.size() > kMaxPendingBytes) {
			return;
		}
		pending.append(data);
		return;
	}

	const auto result = SteamNetworkingSockets()->SendMessageToConnection(connection,
		data.constData(), static_cast<uint32>(data.size()),
		k_nSteamNetworkingSend_Reliable, nullptr);
}

void GnsPeerLink::close() {
	if (!open) {
		return;
	}

	open = false;
	connected = false;
	pending.clear();
	GnsRuntime::instance().unregisterLink(connection);

	if (connection != k_HSteamNetConnection_Invalid) {
		SteamNetworkingSockets()->CloseConnection(connection, 0, "bye", true);
	}
}

bool GnsPeerLink::isOpen() const {
	return open;
}

void GnsPeerLink::setConnected() {
	connected = true;
	flushPending();
}

void GnsPeerLink::notifyClosed() {
	if (!open) {
		return;
	}

	open = false;
	connected = false;
	pending.clear();
	GnsRuntime::instance().unregisterLink(connection);

	if (receiver) {
		receiver->onLinkClosed();
	}
}

void GnsPeerLink::deliver(const QByteArray& data) {
	if (!open || !receiver) {
		return;
	}
	receiver->onLinkData(data);
}

HSteamNetConnection GnsPeerLink::handle() const {
	return connection;
}

bool GnsPeerLink::flushPending() {
	if (pending.isEmpty()) {
		return true;
	}

	const auto data = pending;
	pending.clear();

	const auto result = SteamNetworkingSockets()->SendMessageToConnection(connection,
		data.constData(), static_cast<uint32>(data.size()),
		k_nSteamNetworkingSend_Reliable, nullptr);
	return result == k_EResultOK;
}
