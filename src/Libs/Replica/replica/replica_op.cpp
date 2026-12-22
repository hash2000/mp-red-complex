#include "Libs/Replica/replica/replica_op.h"

QJsonObject ReplicaOp::toJson() const {
	return QJsonObject{
		{ QStringLiteral("id"), id },
		{ QStringLiteral("stream"), streamId },
		{ QStringLiteral("actor"), actor },
		{ QStringLiteral("type"), type },
		{ QStringLiteral("actorSeq"), static_cast<qint64>(actorSeq) },
		{ QStringLiteral("serverSeq"), static_cast<qint64>(serverSeq) },
		{ QStringLiteral("clock"), static_cast<qint64>(clock) },
		{ QStringLiteral("payload"), payload },
		{ QStringLiteral("createdAt"), createdAtMs },
	};
}

ReplicaOp ReplicaOp::fromJson(const QJsonObject& object) {
	ReplicaOp op;
	op.id = object.value(QStringLiteral("id")).toString();
	op.streamId = object.value(QStringLiteral("stream")).toString();
	op.actor = object.value(QStringLiteral("actor")).toString();
	op.type = object.value(QStringLiteral("type")).toString();
	op.actorSeq = static_cast<quint64>(
		object.value(QStringLiteral("actorSeq")).toInteger());
	op.serverSeq = static_cast<quint64>(
		object.value(QStringLiteral("serverSeq")).toInteger());
	op.clock = static_cast<quint64>(
		object.value(QStringLiteral("clock")).toInteger());
	op.payload = object.value(QStringLiteral("payload")).toObject();
	op.createdAtMs = object.value(QStringLiteral("createdAt")).toInteger();
	return op;
}
