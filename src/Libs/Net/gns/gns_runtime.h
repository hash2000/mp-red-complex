#pragma once
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QString>
#include <QVector>

#include <steam/steamnetworkingsockets.h>

class GnsPeerLink;
class GnsPeerTransport;

/// Общий рантайм GNS: инициализация, единый callback и опрос сообщений.
///
/// GNS — глобальная библиотека на процесс, поэтому все транспорты делят один
/// рантайм; это позволяет поднимать два транспорта в одном процессе в тестах.
class GnsRuntime : public QObject {
public:
	static GnsRuntime& instance();

	bool ensureStarted(QString* error = nullptr);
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
