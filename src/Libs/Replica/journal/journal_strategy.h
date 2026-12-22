#pragma once
#include "Libs/Replica/i_replica_strategy.h"

#include <QVector>

/// Упорядоченный append-only журнал: чат, аудит, события.
class JournalStrategy final : public IReplicaStrategy {
public:
	Kind kind() const override;
	bool validate(const ReplicaOp& op, bool remote,
		QString* error = nullptr) const override;
	bool apply(const ReplicaOp& op, QString* error = nullptr) override;
	QJsonObject snapshot() const override;
	bool restore(const QJsonObject& snapshot, QString* error = nullptr) override;
	quint64 revision() const override;
	const QVector<ReplicaOp>& entries() const;

private:
	QVector<ReplicaOp> items;
};
