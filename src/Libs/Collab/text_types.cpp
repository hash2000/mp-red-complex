#include "Libs/Collab/text_types.h"

QJsonObject CollabCharId::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("c"), static_cast<qint64>(counter));
	object.insert(QStringLiteral("r"), replica);
	return object;
}

std::optional<CollabCharId> CollabCharId::fromJson(const QJsonObject& object) {
	if (!object.contains(QStringLiteral("c")) || !object.contains(QStringLiteral("r"))) {
		return std::nullopt;
	}

	CollabCharId id;
	id.counter = static_cast<quint64>(object.value(QStringLiteral("c")).toVariant().toULongLong());
	id.replica = object.value(QStringLiteral("r")).toString();
	if (!id.isRoot() && id.replica.isEmpty()) {
		return std::nullopt;
	}
	return id;
}

QJsonObject CollabTextChar::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("id"), id.toJson());
	object.insert(QStringLiteral("origin"), origin.toJson());
	object.insert(QStringLiteral("value"), value.left(1));
	object.insert(QStringLiteral("deleted"), deleted);
	return object;
}

std::optional<CollabTextChar> CollabTextChar::fromJson(const QJsonObject& object) {
	const auto id = CollabCharId::fromJson(object.value(QStringLiteral("id")).toObject());
	const auto origin = CollabCharId::fromJson(
		object.value(QStringLiteral("origin")).toObject());
	if (!id || !origin || id->isRoot()) {
		return std::nullopt;
	}

	CollabTextChar character;
	character.id = *id;
	character.origin = *origin;
	character.value = object.value(QStringLiteral("value")).toString().left(1);
	character.deleted = object.value(QStringLiteral("deleted")).toBool(false);
	if (character.value.isEmpty()) {
		return std::nullopt;
	}
	return character;
}
