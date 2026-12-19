#pragma once
#include <QJsonObject>
#include <QString>

/// Одна операция реплики. Одинаковый конверт используется и для
/// упорядоченного журнала (чат), и для CRDT-состояния (доска).
struct ReplicaOp {
	QString id;
	QString streamId;
	QString actor;
	QString type;
	quint64 actorSeq = 0;
	quint64 serverSeq = 0;
	quint64 clock = 0;
	QJsonObject payload;
	qint64 createdAtMs = 0;

	QJsonObject toJson() const;
	static ReplicaOp fromJson(const QJsonObject& object);
};
