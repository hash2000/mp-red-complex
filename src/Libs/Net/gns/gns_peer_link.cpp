#include "Libs/Net/gns/gns_peer_link.h"
#include "Libs/Net/gns/gns_runtime.h"

#include <steam/steamnetworkingtypes.h>

#include <QDebug>

namespace {

// Локальный предел очереди на кадры в памяти (не буфер GNS): ограничивает
// расход памяти, но не мешает обычному пушу вложений, пока GNS освобождает буфер.
constexpr qint64 kMaxOutgoingBytes = 64 * 1024 * 1024;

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

bool GnsPeerLink::send(const QByteArray& data) {
	if (!open) {
		return false;
	}
	if (outgoingBytes + data.size() > kMaxOutgoingBytes) {
		return false;
	}

	// Каждый кадр очереди остаётся отдельным сообщением GNS: склейка нескольких
	// кадров в один пакет упиралась бы в лимит размера сообщения GNS.
	outgoingQueue.enqueue(data);
	outgoingBytes += data.size();
	flushOutgoing();
	return true;
}

bool GnsPeerLink::flushOutgoing() {
	if (!open || !connected || connection == k_HSteamNetConnection_Invalid) {
		return false;
	}
	auto* sockets = SteamNetworkingSockets();
	if (!sockets) {
		return false;
	}

	while (!outgoingQueue.isEmpty()) {
		const QByteArray& next = outgoingQueue.head();
		const qint64 size = next.size();
		const EResult result = sockets->SendMessageToConnection(connection,
			next.constData(), static_cast<uint32>(size),
			k_nSteamNetworkingSend_Reliable, nullptr);
		if (result != k_EResultOK) {
			if (result != k_EResultLimitExceeded && result != k_EResultBusy
				&& result != k_EResultRateLimitExceeded) {
				qWarning() << "GnsPeerLink SendMessage failed:" << int(result)
					<< size;
			}
			// Буфер GNS (по умолчанию 512 КиБ) временно полон: кадр остаётся
			// первым в очереди и повторится на следующем тике GnsRuntime.
			return false;
		}
		outgoingQueue.dequeue();
		outgoingBytes -= size;
	}
	return true;
}

void GnsPeerLink::close() {
	if (!open) {
		return;
	}

	open = false;
	connected = false;
	outgoingQueue.clear();
	outgoingBytes = 0;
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
	flushOutgoing();
}

void GnsPeerLink::notifyClosed() {
	if (!open) {
		return;
	}

	open = false;
	connected = false;
	outgoingQueue.clear();
	outgoingBytes = 0;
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
