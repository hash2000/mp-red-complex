#pragma once
#include <QByteArray>
#include <QString>

/// Сетевое событие Collab для отладочного документа.
///
/// Payload уже очищен от секретов и пригоден для показа пользователю.
struct CollabDebugEvent {
	qint64 timestampMs = 0;
	QString direction;   ///< "in" или "out"
	QString serviceId;
	QString serviceName;
	QString user;
	QByteArray payload;
};
