#include "Libs/Replica/replica/replica_sync.h"

#include <QJsonArray>

QJsonObject ReplicaSyncRequest::toJson() const {
	QJsonObject versions;
	for (auto it = version.constBegin(); it != version.constEnd(); ++it) {
		versions.insert(it.key(), static_cast<qint64>(it.value()));
	}
	return QJsonObject{
		{ QStringLiteral("stream"), streamId },
		{ QStringLiteral("lastServerSeq"),
			static_cast<qint64>(lastServerSeq) },
		{ QStringLiteral("version"), versions },
	};
}

ReplicaSyncRequest ReplicaSyncRequest::fromJson(const QJsonObject& object) {
	ReplicaSyncRequest request;
	request.streamId = object.value(QStringLiteral("stream")).toString();
	request.lastServerSeq = static_cast<quint64>(
		object.value(QStringLiteral("lastServerSeq")).toInteger());
	const QJsonObject versions = object.value(QStringLiteral("version")).toObject();
	for (auto it = versions.constBegin(); it != versions.constEnd(); ++it) {
		request.version.insert(it.key(),
			static_cast<quint64>(it.value().toInteger()));
	}
	return request;
}

QJsonObject ReplicaSyncResponse::toJson() const {
	QJsonArray array;
	for (const auto& op : operations) {
		array.append(op.toJson());
	}
	return QJsonObject{
		{ QStringLiteral("stream"), streamId },
		{ QStringLiteral("revision"), static_cast<qint64>(revision) },
		{ QStringLiteral("snapshot"), snapshot },
		{ QStringLiteral("operations"), array },
	};
}

ReplicaSyncResponse ReplicaSyncResponse::fromJson(const QJsonObject& object) {
	ReplicaSyncResponse response;
	response.streamId = object.value(QStringLiteral("stream")).toString();
	response.revision = static_cast<quint64>(
		object.value(QStringLiteral("revision")).toInteger());
	response.snapshot = object.value(QStringLiteral("snapshot")).toObject();
	for (const auto& value : object.value(QStringLiteral("operations")).toArray()) {
		response.operations.append(ReplicaOp::fromJson(value.toObject()));
	}
	return response;
}
