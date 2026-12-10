#pragma once
#include "Libs/Net/net_types.h"

#include <QHash>
#include <QObject>
#include <QTcpServer>

class QTcpSocket;
struct RelayFrame;

/// TCP-релей для сетей, где недоступны прямой адрес, ICE или SDR.
///
/// Сервер хранит только peerId, appId и пару соединений; полезная нагрузка
/// пересылается сразу и не сохраняется. Клиенты — RelayTransport.
class RelayServer final : public QObject {
public:
	explicit RelayServer(QObject* parent = nullptr);
	~RelayServer() override;

	bool start(quint16 port = 0);
	void stop();
	bool isRunning() const;
	quint16 port() const;
	int peerCount() const;

private:
	struct Client;

	void onNewConnection();
	void readClient(Client* client);
	void handleFrame(Client* client, const RelayFrame& frame);
	void send(Client* client, const RelayFrame& frame);
	void unpair(Client* client);
	void dropClient(Client* client, const QString& error = {});

	QTcpServer server;
	QHash<QTcpSocket*, Client*> bySocket;
	QHash<PeerId, Client*> byPeer;
};
