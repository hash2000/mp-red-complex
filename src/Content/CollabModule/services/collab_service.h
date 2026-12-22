#pragma once
#include "Libs/Collab/collab_presence.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Net/net_types.h"

#include <QHash>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include <memory>

class UsersService;
class CollabNetworkService;
class CollabSession;

/// Связывает сетевой узел с репликами: host/join, сессии пиров, локальные
/// операции и presence. Транспорт принадлежит CollabNetworkService, поэтому
/// служба не создаёт и не останавливает его сама.
class CollabService final : public QObject {
	Q_OBJECT

public:
	explicit CollabService(UsersService* users, CollabNetworkService* network,
		QObject* parent = nullptr);
	~CollabService() override;

	bool host(quint16 port, const QString& password, QString* error = nullptr);
	bool join(const QString& address, const QString& password, QString* error = nullptr);
	void leave();

	bool isActive() const;
	bool isHosting() const;
	PeerId localPeerId() const;
	quint16 localPort() const;
	QVector<PeerSessionInfo> peers() const;
	QVector<PeerInfo> discoveredPeers() const;
	QVector<CollabPresence> presence() const;

	TextReplica* text() const;
	WhiteboardReplica* board() const;

	void insertText(int index, const QString& value);
	void removeText(int index, int count);
	CollabShape addStroke(const QVector<QPointF>& points, const QString& color,
		double width = 2.0);
	void clearBoard();
	void updatePresence(int cursor);

signals:
	void textChanged();
	void boardChanged();
	void presenceChanged();
	void statusChanged();
	void errorOccurred(const QString& message);

private:
	void onPeerConnected(const PeerSessionInfo& session);
	void onPeerDisconnected(const PeerId& peer, DisconnectReason reason);
	void onMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload);
	void syncReplicaId();
	void broadcastTextInsert(const QVector<CollabTextChar>& characters);
	void broadcastTextDelete(const QVector<CollabCharId>& ids);
	void broadcastBoardUpsert(const CollabShape& shape);

	struct Private;
	std::unique_ptr<Private> d;
};
