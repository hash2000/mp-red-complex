#pragma once
#include "Libs/Replica/replica/replica_op.h"

#include <QVector>

/// Хранилище операций потока. Операции immutable, кроме serverSeq,
/// который назначает сервер после подтверждения.
class IOperationStore {
public:
	virtual ~IOperationStore() = default;

	virtual bool append(const ReplicaOp& op, QString* error = nullptr) = 0;
	virtual bool contains(const QString& opId) const = 0;
	virtual bool setServerSeq(const QString& opId, quint64 serverSeq,
		QString* error = nullptr) = 0;
	virtual bool loadSince(const QString& streamId, quint64 afterServerSeq,
		QVector<ReplicaOp>* operations, QString* error = nullptr) const = 0;
	virtual bool loadAll(const QString& streamId,
		QVector<ReplicaOp>* operations, QString* error = nullptr) const = 0;
	virtual bool clearBefore(const QString& streamId, quint64 serverSeq,
		QString* error = nullptr) = 0;
	virtual quint64 lastServerSeq(const QString& streamId) const = 0;
};
