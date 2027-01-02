#pragma once

#include "Libs/Collab/room/i_collab_room_store.h"
#include "Libs/Collab/catalog/service_catalog.h"
#include "Libs/Net/net_types.h"

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

struct CollabRoomCoreConfig {
	QString serverPeerIdHex;
	QString serverName = QStringLiteral("CollabRoom");
	int maxPeers = 64;
	int maxParticipants = 128;
	/// Режим гостевая комната → лобби → сервисы (по умолчанию выключен для
	/// совместимости headless CollabRoom и старых клиентов).
	bool lobbyRequired = false;
	QString guestRoomId = QStringLiteral("guest-lobby");
};

struct CollabRoomCallbacks {
	std::function<void(const PeerId& peer, ChannelId channel,
		const QByteArray& payload)> sendToPeer;
	std::function<bool(const PeerId& peer)> isPeerConnected;
	std::function<QString(const PeerId& peer)> userHashForPeer;
	std::function<QString(const PeerId& peer)> subjectForPeer;
	/// Локальное сообщение пира из handleChat после записи в store (и идемпотентный
	/// повтор): вызывается после ack и live-рассылки, чтобы мост общего
	/// пространства переслал его в CollabHostService. Для сообщений, вставленных
	/// через ingestBridgedChatMessage, не вызывается.
	std::function<void(const PeerId& peer, const ChatMessage& message)> onLocalChat;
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
	/// Каталог для конкретного пира: гость лобби-режима видит только гостевую
	/// комнату, участник лобби — сервисы с его canView (без гостевой).
	ServiceCatalog catalogForPeer(const PeerId& peer) const;
	void setLobbyApprovedSubjects(const QSet<QString>& subjects);
	bool isPeerLobbyApproved(const PeerId& peer) const;
	void notifyPeerLobbyApproved(const PeerId& peer);
	void notifyPeerLobbyDenied(const PeerId& peer, const QString& reason);
	AccessPolicy policyForService(const QString& serviceId) const;
	QHash<QString, QString> rolesForService(const QString& serviceId) const;

	/// Комнаты моста общего пространства (для них права пира могут приходить
	/// извне через setBridgePeerRights, а иначе используются policy комнаты).
	void setBridgeServiceIds(const QSet<QString>& serviceIds,
		const QSet<QString>& remoteServiceIds = {});
	QSet<QString> bridgeServiceIds() const;
	void setBridgePeerRights(const PeerId& peer, const QString& serviceId,
		const EffectiveRights& rights);
	bool hasBridgePeerRights(const PeerId& peer, const QString& serviceId) const;
	void clearBridgePeerRights(const PeerId& peer);
	/// Вставить сообщение общего журнала/удалённого моста в локальный store с
	/// новым монотонным serverSeq и разослать live-подписчикам комнаты с фильтром
	/// canView пира. Дедупликация по (serviceId, id); ack и onLocalChat не вызываются.
	bool ingestBridgedChatMessage(const QString& serviceId,
		const ChatMessage& message);
	bool loadStoredChatPage(const QString& serviceId, qint64 afterSeq, int limit,
		ChatSyncStorePage* out) const;
	bool removeService(const QString& serviceId, QString* error = nullptr);
	QJsonObject statusSummary() const;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
