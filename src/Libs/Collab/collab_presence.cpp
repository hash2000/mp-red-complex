#include "Libs/Collab/collab_presence.h"

#include <QJsonArray>
#include <QJsonValue>

namespace {

QJsonObject pointToJson(const QPointF& point) {
	QJsonObject object;
	object.insert(QStringLiteral("x"), point.x());
	object.insert(QStringLiteral("y"), point.y());
	return object;
}

QPointF pointFromJson(const QJsonObject& object) {
	return QPointF(object.value(QStringLiteral("x")).toDouble(),
		object.value(QStringLiteral("y")).toDouble());
}

QJsonObject rectToJson(const QRectF& rect) {
	QJsonObject object;
	object.insert(QStringLiteral("x"), rect.x());
	object.insert(QStringLiteral("y"), rect.y());
	object.insert(QStringLiteral("w"), rect.width());
	object.insert(QStringLiteral("h"), rect.height());
	return object;
}

QRectF rectFromJson(const QJsonObject& object) {
	return QRectF(object.value(QStringLiteral("x")).toDouble(),
		object.value(QStringLiteral("y")).toDouble(),
		object.value(QStringLiteral("w")).toDouble(),
		object.value(QStringLiteral("h")).toDouble());
}

} // namespace

QJsonObject CollabPresence::toJson() const {
	QJsonObject object;
	if (!peerId.isEmpty()) {
		object.insert(QStringLiteral("peer"), peerId);
	}
	if (!name.isEmpty()) {
		object.insert(QStringLiteral("name"), name);
	}
	object.insert(QStringLiteral("cursor"), cursor);
	if (!color.isEmpty()) {
		object.insert(QStringLiteral("color"), color);
	}
	if (!doc.isEmpty()) {
		object.insert(QStringLiteral("doc"), doc);
	}
	object.insert(QStringLiteral("seq"), QJsonValue(static_cast<qint64>(seq)));
	object.insert(QStringLiteral("boardCursor"), pointToJson(boardCursor));
	if (!selection.isEmpty()) {
		object.insert(QStringLiteral("selection"), QJsonArray::fromStringList(selection));
	}
	if (!selectionFrame.isNull()) {
		object.insert(QStringLiteral("selectionFrame"), rectToJson(selectionFrame));
	}
	if (!view.isNull()) {
		object.insert(QStringLiteral("view"), rectToJson(view));
	}
	if (!tool.isEmpty()) {
		object.insert(QStringLiteral("tool"), tool);
	}
	object.insert(QStringLiteral("visible"), visible);
	return object;
}

CollabPresence CollabPresence::fromJson(const QJsonObject& object) {
	CollabPresence presence;
	presence.peerId = object.value(QStringLiteral("peer")).toString();
	presence.name = object.value(QStringLiteral("name")).toString();
	presence.cursor = object.value(QStringLiteral("cursor")).toInt(-1);
	presence.color = object.value(QStringLiteral("color")).toString();
	presence.doc = object.value(QStringLiteral("doc")).toString();
	presence.seq = static_cast<quint64>(qMax<qint64>(0,
		object.value(QStringLiteral("seq")).toInteger(0)));
	presence.boardCursor = pointFromJson(
		object.value(QStringLiteral("boardCursor")).toObject());
	for (const auto& entry : object.value(QStringLiteral("selection")).toArray()) {
		presence.selection.append(entry.toString());
	}
	presence.selectionFrame = rectFromJson(
		object.value(QStringLiteral("selectionFrame")).toObject());
	presence.view = rectFromJson(object.value(QStringLiteral("view")).toObject());
	presence.tool = object.value(QStringLiteral("tool")).toString();
	presence.visible = object.value(QStringLiteral("visible")).toBool(true);
	return presence;
}
