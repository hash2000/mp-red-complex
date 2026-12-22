#include "Libs/Replica/crdt/crdt_strategy.h"
#include "Libs/Replica/crdt/crdt_state.h"

#include <utility>

CrdtStrategy::CrdtStrategy(std::unique_ptr<ICrdtState> state)
	: state(std::move(state)) {
}

IReplicaStrategy::Kind CrdtStrategy::kind() const {
	return Kind::Crdt;
}

bool CrdtStrategy::validate(const ReplicaOp& op, bool remote,
	QString* error) const {
	if (!state) {
		if (error) {
			*error = QStringLiteral("CRDT-состояние не задано.");
		}
		return false;
	}
	return state->validate(op, remote, error);
}

bool CrdtStrategy::apply(const ReplicaOp& op, QString* error) {
	return state ? state->apply(op, error) : false;
}

QJsonObject CrdtStrategy::snapshot() const {
	return state ? state->snapshot() : QJsonObject();
}

bool CrdtStrategy::restore(const QJsonObject& snapshot, QString* error) {
	return state ? state->restore(snapshot, error) : false;
}

quint64 CrdtStrategy::revision() const {
	return state ? state->revision() : 0;
}
