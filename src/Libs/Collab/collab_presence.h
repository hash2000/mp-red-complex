#pragma once
#include <QJsonObject>
#include <QString>

/// Позиция пира на доске/в тексте. В сеть уходит только публичная информация.
struct CollabPresence {
	QString peerId;
	QString name;
	int cursor = -1;
	QString color;

	QJsonObject toJson() const;
	static CollabPresence fromJson(const QJsonObject& object);
};
