#pragma once
#include "Libs/Replica/replica/replica_op.h"

#include <QHash>
#include <QJsonObject>
#include <QVector>

/// Запрос на досыл операций после переподключения.
struct ReplicaSyncRequest {
	QString streamId;
	quint64 lastServerSeq = 0;
	QHash<QString, quint64> version;

	QJsonObject toJson() const;
	static ReplicaSyncRequest fromJson(const QJsonObject& object);
};

/// Ответ сервера: снапшот и/или хвост операций.
struct ReplicaSyncResponse {
	QString streamId;
	quint64 revision = 0;
	QJsonObject snapshot;
	QVector<ReplicaOp> operations;

	QJsonObject toJson() const;
	static ReplicaSyncResponse fromJson(const QJsonObject& object);
};

/// Транспортный контракт реплики. Конкретная реализация может использовать
/// CollabNetworkService, WebSocket, локальный loopback или тестовый канал.
class IReplicaTransport {
public:
	virtual ~IReplicaTransport() = default;

	virtual bool sendOperation(const ReplicaOp& op, QString* error = nullptr) = 0;
	virtual bool requestSync(const ReplicaSyncRequest& request,
		QString* error = nullptr) = 0;
};
