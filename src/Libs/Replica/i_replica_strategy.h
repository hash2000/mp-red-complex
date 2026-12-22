#pragma once
#include "Libs/Replica/replica/replica_op.h"

#include <QJsonObject>

/// Доменные правила реплики: журнал (чат) или CRDT (доска).
class IReplicaStrategy {
public:
	virtual ~IReplicaStrategy() = default;

	enum class Kind {
		Journal,
		Crdt,
	};

	virtual Kind kind() const = 0;
	virtual bool validate(const ReplicaOp& op, bool remote,
		QString* error = nullptr) const = 0;
	virtual bool apply(const ReplicaOp& op, QString* error = nullptr) = 0;
	virtual QJsonObject snapshot() const = 0;
	virtual bool restore(const QJsonObject& snapshot,
		QString* error = nullptr) = 0;
	virtual quint64 revision() const = 0;
};
