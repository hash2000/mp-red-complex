#pragma once
#include "Libs/Replica/replica/replica_op.h"

#include <QJsonObject>

/// Материализованное состояние конкретного CRDT-документа.
class ICrdtState {
public:
	virtual ~ICrdtState() = default;

	virtual bool validate(const ReplicaOp& op, bool remote,
		QString* error = nullptr) const = 0;
	virtual bool apply(const ReplicaOp& op, QString* error = nullptr) = 0;
	virtual QJsonObject snapshot() const = 0;
	virtual bool restore(const QJsonObject& snapshot,
		QString* error = nullptr) = 0;
	virtual quint64 revision() const = 0;
};
