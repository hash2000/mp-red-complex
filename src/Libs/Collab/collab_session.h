#pragma once
#include "Libs/Collab/collab_presence.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Net/net_types.h"

#include <QByteArray>
#include <QString>

#include <functional>

/// Одна сессия с конкретным пиром. Реплики общие для всех пиров (их держит
/// CollabService), сессия только кодирует/декодирует сообщения и отправляет их
/// в канал документа/присутствия.
class CollabSession {
public:
	using SendFunction = std::function<bool(ChannelId, const QByteArray&)>;

	CollabSession(QString peerId, QString peerName, TextReplica* text,
		WhiteboardReplica* board);

	const QString& peerId() const;
	const QString& peerName() const;

	void setSendFunction(SendFunction send);
	void start();

	void sendSnapshot();
	void sendTextInsert(const QVector<CollabTextChar>& characters);
	void sendTextDelete(const QVector<CollabCharId>& ids);
	void sendBoardUpsert(const CollabShape& shape);
	void sendBoardRemove(const QString& id);
	void sendPresence(const CollabPresence& presence);

	void onChannelData(ChannelId channel, const QByteArray& payload);

	std::function<void(const CollabPresence&)> presenceReceived;

private:
	bool send(ChannelId channel, const QByteArray& payload);

	QString remotePeerId;
	QString remotePeerName;
	TextReplica* text = nullptr;
	WhiteboardReplica* board = nullptr;
	SendFunction sendFunction;
};
