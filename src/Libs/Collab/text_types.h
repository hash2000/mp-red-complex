#pragma once
#include <QJsonObject>
#include <QString>

#include <optional>

/// Идентификатор символа в текстовой CRDT.
///
/// Пара (lamport, replica) уникальна; счётчик задаёт порядок вставок, replica
/// разрешает одновременные вставки. Корень (origin для начала текста) — 0/"".
struct CollabCharId {
	quint64 counter = 0;
	QString replica;

	bool isRoot() const {
		return counter == 0 && replica.isEmpty();
	}
	QString key() const {
		return QString::number(counter) + QLatin1Char('/') + replica;
	}
	bool operator==(const CollabCharId& other) const {
		return counter == other.counter && replica == other.replica;
	}
	bool operator<(const CollabCharId& other) const {
		if (counter != other.counter) {
			return counter < other.counter;
		}
		return replica < other.replica;
	}

	QJsonObject toJson() const;
	static std::optional<CollabCharId> fromJson(const QJsonObject& object);
};

/// Один символ с происхождением: после какого символа он вставлен.
struct CollabTextChar {
	CollabCharId id;
	CollabCharId origin;
	QString value;
	bool deleted = false;

	QJsonObject toJson() const;
	static std::optional<CollabTextChar> fromJson(const QJsonObject& object);
};
