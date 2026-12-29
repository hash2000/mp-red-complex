#pragma once
#include "Libs/Net/net_types.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <QString>
#include <QVector>

#include <steam/steamnetworkingsockets.h>

class GnsPeerLink;
class GnsPeerTransport;

/// Преобразует peerId (32 hex) в GNS-идентичность GenericBytes.
bool gnsIdentityFromPeerId(const PeerId& peerId, SteamNetworkingIdentity* identity);
PeerId peerIdFromGnsIdentity(const SteamNetworkingIdentity& identity);

/// Общий рантайм GNS: инициализация, единый callback и опрос сообщений.
///
/// GNS — глобальная библиотека на процесс, поэтому все транспорты делят один
/// рантайм; это позволяет поднимать два транспорта в одном процессе в тестах.
class GnsRuntime : public QObject {
public:
	static GnsRuntime& instance();

	/// Инициализирует GNS. `identity` задаёт локальную идентичность для P2P
	/// (обычно из peerId); при повторном вызове она не меняется, пока живы
	/// соединения или listen-сокеты.
	bool ensureStarted(const SteamNetworkingIdentity* identity, bool relay,
		QString* error = nullptr);
	bool isStarted() const;

	void addTransport(GnsPeerTransport* transport);
	void removeTransport(GnsPeerTransport* transport);

	void registerLink(HSteamNetConnection connection, GnsPeerLink* link);
	void unregisterLink(HSteamNetConnection connection);
	void registerListen(HSteamListenSocket socket, GnsPeerTransport* transport);
	void unregisterListen(HSteamListenSocket socket);

	void handleStatus(SteamNetConnectionStatusChangedCallback_t* info);
	void poll();

private:
	GnsRuntime() = default;

	QTimer* pollTimer = nullptr;
	bool initialized = false;
	QVector<GnsPeerTransport*> transports;
	QHash<HSteamNetConnection, GnsPeerLink*> links;
	QHash<HSteamListenSocket, GnsPeerTransport*> listeners;
};

void GnsStatusCallback(SteamNetConnectionStatusChangedCallback_t* info);
