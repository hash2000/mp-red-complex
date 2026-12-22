#pragma once
#include "Libs/Replica/i_replica_strategy.h"

#include <memory>

class ICrdtState;

/// Стратегия для CRDT: правила слияния задаёт доменное состояние.
class CrdtStrategy final : public IReplicaStrategy {
public:
	explicit CrdtStrategy(std::unique_ptr<ICrdtState> state);

	Kind kind() const override;
	bool validate(const ReplicaOp& op, bool remote,
		QString* error = nullptr) const override;
	bool apply(const ReplicaOp& op, QString* error = nullptr) override;
	QJsonObject snapshot() const override;
	bool restore(const QJsonObject& snapshot, QString* error = nullptr) override;
	quint64 revision() const override;

private:
	std::unique_ptr<ICrdtState> state;
};
