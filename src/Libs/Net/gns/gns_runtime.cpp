#include "Libs/Net/gns/gns_runtime.h"
#include "Libs/Net/gns/gns_peer_link.h"
#include "Libs/Net/gns/gns_peer_transport.h"

#include <QTimer>

#include <steam/isteamnetworkingutils.h>
#include <steam/steamnetworkingtypes.h>

bool gnsIdentityFromPeerId(const PeerId& peerId, SteamNetworkingIdentity* identity) {
	if (!identity || peerId.size() != 32) {
		return false;
	}
	for (const char symbol : peerId) {
		if (!((symbol >= '0' && symbol <= '9')
			|| (symbol >= 'a' && symbol <= 'f')
			|| (symbol >= 'A' && symbol <= 'F'))) {
			return false;
		}
	}

	const auto bytes = QByteArray::fromHex(peerId);
	if (bytes.size() != 16) {
		return false;
	}

	identity->Clear();
	return identity->SetGenericBytes(bytes.constData(), 16);
}

PeerId peerIdFromGnsIdentity(const SteamNetworkingIdentity& identity) {
	int size = 0;
	const uint8* bytes = identity.GetGenericBytes(size);
	if (!bytes || size != 16) {
		return {};
	}
	return QByteArray(reinterpret_cast<const char*>(bytes), size).toHex();
}

GnsRuntime& GnsRuntime::instance() {
	static GnsRuntime runtime;
	return runtime;
}

bool GnsRuntime::ensureStarted(const SteamNetworkingIdentity* identity, bool relay,
	QString* error) {
	if (initialized) {
		if (identity && !identity->IsInvalid() && links.isEmpty() && listeners.isEmpty()) {
			SteamNetworkingSockets()->ResetIdentity(identity);
		}
		if (relay) {
			SteamNetworkingUtils()->InitRelayNetworkAccess();
		}
		return true;
	}

	SteamNetworkingErrMsg errorMessage = {};
	if (!GameNetworkingSockets_Init(identity, errorMessage)) {
		if (error) {
			*error = QString::fromUtf8(errorMessage);
		}
		return false;
	}

	if (!SteamNetworkingUtils()->SetGlobalCallback_SteamNetConnectionStatusChanged(
			&GnsStatusCallback)) {
		if (error) {
			*error = QStringLiteral("Не удалось установить callback GNS.");
		}
		GameNetworkingSockets_Kill();
		return false;
	}

	if (relay) {
		SteamNetworkingUtils()->InitRelayNetworkAccess();
	}

	pollTimer = new QTimer(this);
	pollTimer->setInterval(10);
	QObject::connect(pollTimer, &QTimer::timeout, this, &GnsRuntime::poll);
	pollTimer->start();

	initialized = true;
	return true;
}

bool GnsRuntime::isStarted() const {
	return initialized;
}

void GnsRuntime::addTransport(GnsPeerTransport* transport) {
	if (transport && !transports.contains(transport)) {
		transports.append(transport);
	}
}

void GnsRuntime::removeTransport(GnsPeerTransport* transport) {
	transports.removeAll(transport);
}

void GnsRuntime::registerLink(HSteamNetConnection connection, GnsPeerLink* link) {
	links.insert(connection, link);
}

void GnsRuntime::unregisterLink(HSteamNetConnection connection) {
	links.remove(connection);
}

void GnsRuntime::registerListen(HSteamListenSocket socket,
	GnsPeerTransport* transport) {
	listeners.insert(socket, transport);
}

void GnsRuntime::unregisterListen(HSteamListenSocket socket) {
	listeners.remove(socket);
}

void GnsRuntime::handleStatus(SteamNetConnectionStatusChangedCallback_t* info) {
	if (!info) {
		return;
	}

	const auto state = info->m_info.m_eState;
	const auto connection = info->m_hConn;

	if (state == k_ESteamNetworkingConnectionState_Connecting) {
		// Исходящее соединение тоже приходит в Connecting, но без listen-сокета:
		// его нельзя принимать и закрывать как входящее.
		if (info->m_info.m_hListenSocket == k_HSteamListenSocket_Invalid) {
			return;
		}

		const auto transport = listeners.value(info->m_info.m_hListenSocket);
		if (transport && transport->acceptIncoming(connection)) {
			SteamNetworkingSockets()->AcceptConnection(connection);
		}
		else {
			SteamNetworkingSockets()->CloseConnection(connection, 0, "rejected", false);
		}
		return;
	}

	auto* link = links.value(connection, nullptr);

	if (state == k_ESteamNetworkingConnectionState_Connected) {
		if (link) {
			link->setConnected();
			return;
		}

		// Входящее соединение: транспорт создаёт линк и отвечающую сторону.
		if (const auto transport = listeners.value(info->m_info.m_hListenSocket)) {
			transport->createIncoming(connection);
		}
		return;
	}

	if (state == k_ESteamNetworkingConnectionState_ClosedByPeer
		|| state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
		if (link) {
			// Дочитываем сообщения до уведомления о закрытии: среди них может
			// быть Bye, и тогда причина будет RemoteRequest, а не TransportError.
			SteamNetworkingMessage_t* messages[32] = {};
			const int count = SteamNetworkingSockets()->ReceiveMessagesOnConnection(
				connection, messages, 32);
			for (int index = 0; index < count; index++) {
				SteamNetworkingMessage_t* message = messages[index];
				if (!message) {
					continue;
				}
				const QByteArray data(static_cast<const char*>(message->m_pData),
					static_cast<int>(message->m_cbSize));
				message->Release();
				link->deliver(data);
			}
			link->notifyClosed();
		}
		SteamNetworkingSockets()->CloseConnection(connection, 0, nullptr, false);
	}
}

void GnsRuntime::poll() {
	auto* sockets = SteamNetworkingSockets();
	if (!sockets) {
		return;
	}

	sockets->RunCallbacks();

	QVector<QPair<HSteamNetConnection, GnsPeerLink*>> snapshot;
	snapshot.reserve(links.size());
	for (auto it = links.cbegin(); it != links.cend(); ++it) {
		snapshot.append({ it.key(), it.value() });
	}

	for (const auto& [connection, link] : snapshot) {
		if (!links.contains(connection) || !link) {
			continue;
		}

		SteamNetworkingMessage_t* messages[32] = {};
		const int count = sockets->ReceiveMessagesOnConnection(connection, messages, 32);
		for (int index = 0; index < count; index++) {
			SteamNetworkingMessage_t* message = messages[index];
			if (!message) {
				continue;
			}

			const QByteArray data(static_cast<const char*>(message->m_pData),
				static_cast<int>(message->m_cbSize));
			message->Release();

			if (!links.contains(connection)) {
				break;
			}
			link->deliver(data);
		}
		if (links.contains(connection) && links.value(connection)) {
			links.value(connection)->flushOutgoing();
		}
	}
}

void GnsStatusCallback(SteamNetConnectionStatusChangedCallback_t* info) {
	GnsRuntime::instance().handleStatus(info);
}
