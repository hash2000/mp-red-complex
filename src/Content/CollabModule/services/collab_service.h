#pragma once
#include "Libs/Collab/collab_presence.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/net_types.h"

#include <QHash>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include <memory>

class UsersService;
class GnsPeerTransport;
class CollabSession;

/// Связывает транспорт с репликами: host/join, сессии пиров, локальные
/// операции и presence. Документы CollabModule подписываются на сигналы
/// textChanged()/boardChanged() и рисуют состояние реплик.
class CollabService final : public QObject, public IPeerTransportListener {
	Q_OBJECT

public:
	explicit CollabService(UsersService* users, QObject* parent = nullptr);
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

	void onPeerDiscovered(const PeerInfo& peer) override;
	void onPeerLost(const PeerId& peer) override;
	void onPeerConnected(const PeerSessionInfo& session) override;
	void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) override;
	void onChannelOpened(const PeerId& peer, const ChannelSpec& channel) override;
	void onMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload) override;
	void onTransportError(const QString& context, const QString& message) override;

signals:
	void textChanged();
	void boardChanged();
	void presenceChanged();
	void statusChanged();
	void errorOccurred(const QString& message);

private:
	bool ensureTransport(quint16 port, const QString& password, bool hosting,
		QString* error);
	TransportConfig buildConfig(quint16 port, const QString& password) const;
	void broadcastTextInsert(const QVector<CollabTextChar>& characters);
	void broadcastTextDelete(const QVector<CollabCharId>& ids);
	void broadcastBoardUpsert(const CollabShape& shape);
	void detachTransport();

	UsersService* users = nullptr;
	std::unique_ptr<TextReplica> textReplica;
	std::unique_ptr<WhiteboardReplica> boardReplica;
	std::unique_ptr<GnsPeerTransport> transport;
	QHash<PeerId, std::shared_ptr<CollabSession>> sessions;
	QHash<PeerId, CollabPresence> presences;
	QString localReplicaId;
	QString password;
	bool hosting = false;
};
