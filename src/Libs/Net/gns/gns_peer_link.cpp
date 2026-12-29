#include "Libs/Net/gns/gns_peer_link.h"
#include "Libs/Net/gns/gns_runtime.h"

#include <steam/steamnetworkingtypes.h>

#include <QDebug>

#include <cstring>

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

int GnsPeerLink::sendFlagsForReliability(Reliability reliability) {
	switch (reliability) {
	case Reliability::Unreliable:
	case Reliability::UnreliableOrdered:
		return k_nSteamNetworkingSend_Unreliable;
	case Reliability::Reliable:
	case Reliability::ReliableOrdered:
		return k_nSteamNetworkingSend_Reliable;
	}
	return k_nSteamNetworkingSend_Reliable;
}

namespace {

bool isUnreliable(Reliability reliability) {
	return reliability == Reliability::Unreliable
		|| reliability == Reliability::UnreliableOrdered;
}

} // namespace

SendStatus GnsPeerLink::send(const QByteArray& data, Reliability reliability) {
	if (!open) {
		return SendStatus::ChannelClosed;
	}
	if (isUnreliable(reliability)) {
		if (!connected || connection == k_HSteamNetConnection_Invalid) {
			return SendStatus::Backpressure;
		}
		auto* sockets = SteamNetworkingSockets();
		if (!sockets) {
			return SendStatus::ChannelClosed;
		}

		// Unreliable кадры никогда не кладутся в очередь повторов: устаревший
		// пакет (курсор, кадр аудио/видео) лучше пропустить, чем доставить позже.
		const EResult result = sockets->SendMessageToConnection(connection,
			data.constData(), static_cast<uint32>(data.size()),
			sendFlagsForReliability(reliability), nullptr);
		if (result == k_EResultOK) {
			return SendStatus::Ok;
		}
		if (result == k_EResultLimitExceeded || result == k_EResultIgnored
			|| result == k_EResultBusy || result == k_EResultRateLimitExceeded) {
			return SendStatus::Backpressure;
		}
		if (result == k_EResultInvalidParam) {
			return SendStatus::TooLarge;
		}
		qWarning() << "GnsPeerLink unreliable SendMessage failed:"
			<< int(result) << data.size();
		return SendStatus::ChannelClosed;
	}

	if (outgoingBytes + data.size() > kMaxOutgoingBytes) {
		return SendStatus::Backpressure;
	}

	// Каждый кадр очереди остаётся отдельным сообщением GNS: склейка нескольких
	// кадров в один пакет упиралась бы в лимит размера сообщения GNS.
	outgoingQueue.enqueue(data);
	outgoingBytes += data.size();
	flushOutgoing();
	return SendStatus::Ok;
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

std::optional<QPair<QHostAddress, quint16>> GnsPeerLink::remoteEndpoint() const {
	if (connection == k_HSteamNetConnection_Invalid || !SteamNetworkingSockets()) {
		return std::nullopt;
	}
	SteamNetConnectionInfo_t info;
	if (!SteamNetworkingSockets()->GetConnectionInfo(connection, &info)) {
		return std::nullopt;
	}
	QHostAddress address;
	if (info.m_addrRemote.IsIPv4()) {
		address = QHostAddress(info.m_addrRemote.GetIPv4());
	}
	else {
		Q_IPV6ADDR ipv6;
		memcpy(ipv6.c, info.m_addrRemote.m_ipv6, 16);
		address = QHostAddress(ipv6);
	}
	if (address.isNull()) {
		return std::nullopt;
	}
	return qMakePair(address, static_cast<quint16>(info.m_addrRemote.m_port));
}

HSteamNetConnection GnsPeerLink::handle() const {
	return connection;
}
