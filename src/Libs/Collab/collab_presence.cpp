#include "Libs/Collab/collab_presence.h"

QJsonObject CollabPresence::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("peer"), peerId);
	object.insert(QStringLiteral("name"), name);
	object.insert(QStringLiteral("cursor"), cursor);
	object.insert(QStringLiteral("color"), color);
	return object;
}

CollabPresence CollabPresence::fromJson(const QJsonObject& object) {
	CollabPresence presence;
	presence.peerId = object.value(QStringLiteral("peer")).toString();
	presence.name = object.value(QStringLiteral("name")).toString();
	presence.cursor = object.value(QStringLiteral("cursor")).toInt(-1);
	presence.color = object.value(QStringLiteral("color")).toString();
	return presence;
}
