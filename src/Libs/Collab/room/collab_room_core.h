#pragma once

#include "Libs/Collab/room/i_collab_room_store.h"
#include "Libs/Collab/catalog/service_catalog.h"
#include "Libs/Net/net_types.h"

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

struct CollabRoomCoreConfig {
	QString serverPeerIdHex;
	QString serverName = QStringLiteral("CollabRoom");
	int maxPeers = 64;
	int maxParticipants = 128;
};

struct CollabRoomCallbacks {
	std::function<void(const PeerId& peer, ChannelId channel,
		const QByteArray& payload)> sendToPeer;
	std::function<bool(const PeerId& peer)> isPeerConnected;
	std::function<QString(const PeerId& peer)> userHashForPeer;
	std::function<QString(const PeerId& peer)> subjectForPeer;
};

/// QtCore-only серверное ядро комнат: каталог, вход, права и проекции
/// RoomBoardRules, доска (board-state и CRDT replica-op), текст, чат через
/// общий ChatJournal, локи, presence-ретрансляция и персистентность снапшотов.
class CollabRoomCore {
public:
	CollabRoomCore(const CollabRoomCoreConfig& config, ICollabRoomStore* store,
		const CollabRoomCallbacks& callbacks);
	~CollabRoomCore();

	bool initialize(QString* error = nullptr);
	bool applyConfigJson(const QJsonDocument& doc, QString* error = nullptr);
	bool applyConfigFile(const QString& path, QString* error = nullptr);
	bool addOrUpdateService(const ServiceDescriptor& descriptor,
		const AccessPolicy& policy, const QHash<QString, QString>& roles,
		QString* error = nullptr);

	void handleMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload);
	void onPeerConnected(const PeerSessionInfo& session);
	void onPeerDisconnected(const PeerId& peer);
	void tick();

	bool flushDirty(QString* error = nullptr);
	bool flushAll(QString* error = nullptr);
	void broadcastCatalog();

	ServiceCatalog catalog() const;
	QJsonObject statusSummary() const;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
