#include "Libs/Collab/whiteboard_replica.h"

#include <QJsonArray>

#include <algorithm>

namespace {

bool isNewer(const CollabShape& candidate, const CollabShape& current) {
	if (candidate.lamport != current.lamport) {
		return candidate.lamport > current.lamport;
	}
	if (candidate.author != current.author) {
		return candidate.author > current.author;
	}
	return candidate.id > current.id;
}

} // namespace

QJsonObject CollabShape::toJson() const {
	QJsonArray coordinates;
	for (const auto& point : points) {
		QJsonObject value;
		value.insert(QStringLiteral("x"), point.x());
		value.insert(QStringLiteral("y"), point.y());
		coordinates.append(value);
	}

	QJsonObject object;
	object.insert(QStringLiteral("id"), id);
	object.insert(QStringLiteral("type"), type);
	object.insert(QStringLiteral("points"), coordinates);
	object.insert(QStringLiteral("color"), color);
	object.insert(QStringLiteral("width"), width);
	object.insert(QStringLiteral("lamport"), static_cast<qint64>(lamport));
	object.insert(QStringLiteral("author"), author);
	object.insert(QStringLiteral("deleted"), deleted);
	return object;
}

std::optional<CollabShape> CollabShape::fromJson(const QJsonObject& object) {
	CollabShape shape;
	shape.id = object.value(QStringLiteral("id")).toString();
	shape.type = object.value(QStringLiteral("type")).toString();
	shape.color = object.value(QStringLiteral("color")).toString();
	shape.width = object.value(QStringLiteral("width")).toDouble(2.0);
	shape.lamport = static_cast<quint64>(
		object.value(QStringLiteral("lamport")).toVariant().toULongLong());
	shape.author = object.value(QStringLiteral("author")).toString();
	shape.deleted = object.value(QStringLiteral("deleted")).toBool(false);

	if (shape.id.isEmpty() || shape.type.isEmpty()) {
		return std::nullopt;
	}

	for (const auto& value : object.value(QStringLiteral("points")).toArray()) {
		const auto point = value.toObject();
		shape.points.append(QPointF(point.value(QStringLiteral("x")).toDouble(),
			point.value(QStringLiteral("y")).toDouble()));
	}
	return shape;
}

WhiteboardReplica::WhiteboardReplica(const QString& replicaId)
	: replica(replicaId) {
}

void WhiteboardReplica::setReplicaId(const QString& replicaId) {
	replica = replicaId;
}

const QString& WhiteboardReplica::replicaId() const {
	return replica;
}

quint64 WhiteboardReplica::lamport() const {
	return nextCounter;
}

CollabShape WhiteboardReplica::addLocal(const QString& type,
	const QVector<QPointF>& points, const QString& color, double width) {
	CollabShape shape;
	shape.id = QStringLiteral("%1/%2").arg(++nextCounter).arg(replica);
	shape.type = type;
	shape.points = points;
	shape.color = color;
	shape.width = width;
	shape.lamport = nextCounter;
	shape.author = replica;

	shapesById.insert(shape.id, shape);
	notifyChanged();
	return shape;
}

bool WhiteboardReplica::removeLocal(const QString& id) {
	const auto it = shapesById.find(id);
	if (it == shapesById.end() || it.value().deleted) {
		return false;
	}
	it.value().deleted = true;
	it.value().lamport = ++nextCounter;
	it.value().author = replica;
	notifyChanged();
	return true;
}

bool WhiteboardReplica::upsertRemote(const CollabShape& shape) {
	const bool changed = applyShape(shape);
	if (changed) {
		notifyChanged();
	}
	return changed;
}

bool WhiteboardReplica::removeRemote(const QString& id) {
	const auto it = shapesById.find(id);
	if (it == shapesById.end()) {
		return false;
	}

	CollabShape tombstone = it.value();
	tombstone.deleted = true;
	tombstone.lamport = qMax(tombstone.lamport + 1, nextCounter + 1);
	nextCounter = qMax(nextCounter, tombstone.lamport);
	const bool changed = applyShape(tombstone);
	if (changed) {
		notifyChanged();
	}
	return changed;
}

QVector<CollabShape> WhiteboardReplica::shapes() const {
	QVector<CollabShape> result;
	for (const auto& shape : shapesById) {
		if (!shape.deleted) {
			result.append(shape);
		}
	}
	std::sort(result.begin(), result.end(), [](const CollabShape& left,
		const CollabShape& right) {
		if (left.lamport != right.lamport) {
			return left.lamport < right.lamport;
		}
		return left.id < right.id;
	});
	return result;
}

QJsonObject WhiteboardReplica::snapshot() const {
	QJsonArray list;
	for (const auto& shape : shapesById) {
		list.append(shape.toJson());
	}

	QJsonObject object;
	object.insert(QStringLiteral("replica"), replica);
	object.insert(QStringLiteral("lamport"), static_cast<qint64>(nextCounter));
	object.insert(QStringLiteral("shapes"), list);
	return object;
}

bool WhiteboardReplica::applySnapshot(const QJsonObject& snapshot, QString* error) {
	const auto list = snapshot.value(QStringLiteral("shapes")).toArray();
	if (snapshot.contains(QStringLiteral("shapes"))
		&& !snapshot.value(QStringLiteral("shapes")).isArray()) {
		if (error) {
			*error = QStringLiteral("Некорректный снапшот доски.");
		}
		return false;
	}

	bool changed = false;
	for (const auto& value : list) {
		const auto shape = CollabShape::fromJson(value.toObject());
		if (shape && applyShape(*shape)) {
			changed = true;
		}
	}
	nextCounter = qMax(nextCounter, static_cast<quint64>(
		snapshot.value(QStringLiteral("lamport")).toVariant().toULongLong()));

	if (changed) {
		notifyChanged();
	}
	return true;
}

void WhiteboardReplica::setChangedCallback(ChangeCallback callback) {
	changed = std::move(callback);
}

bool WhiteboardReplica::applyShape(const CollabShape& shape) {
	if (shape.id.isEmpty()) {
		return false;
	}

	const auto it = shapesById.find(shape.id);
	if (it == shapesById.end()) {
		shapesById.insert(shape.id, shape);
		nextCounter = qMax(nextCounter, shape.lamport);
		return true;
	}
	if (!isNewer(shape, it.value())) {
		return false;
	}

	it.value() = shape;
	nextCounter = qMax(nextCounter, shape.lamport);
	return true;
}

void WhiteboardReplica::notifyChanged() {
	if (changed) {
		changed();
	}
}
