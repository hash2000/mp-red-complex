#pragma once
#include "Libs/Collab/collab_presence.h"
#include "Libs/Net/net_types.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Каналы, которые использует CollabModule поверх IPeerTransport.
inline constexpr ChannelId kCollabDocumentChannel = 1;
inline constexpr ChannelId kCollabPresenceChannel = 7;

/// Сообщения совместной работы (JSON, версия 1).
///
/// Текст и доска передаются операциями; снапшот — при подключении/повторной
/// синхронизации. Presence идёт отдельным каналом и не сохраняется.
namespace CollabMessages {

struct Message {
	QString type;
	QJsonObject body;
};

QByteArray encodeSyncRequest(const QString& serviceId = {},
	const QString& documentId = {}, quint16 listenPort = 0);
QByteArray encodeSnapshot(const TextReplica& text, const WhiteboardReplica& board,
	const QString& serviceId = {}, const QString& documentId = {});
QByteArray encodeTextInsert(const CollabTextChar& character,
	const QString& serviceId = {}, const QString& documentId = {});
QByteArray encodeTextDelete(const CollabCharId& id,
	const QString& serviceId = {}, const QString& documentId = {});
QByteArray encodeBoardUpsert(const CollabShape& shape,
	const QString& serviceId = {}, const QString& documentId = {});
QByteArray encodeBoardRemove(const QString& id,
	const QString& serviceId = {}, const QString& documentId = {});
QByteArray encodePresence(const CollabPresence& presence,
	const QString& serviceId = {}, const QString& documentId = {});

std::optional<Message> decode(const QByteArray& payload, QString* error = nullptr);

} // namespace CollabMessages
