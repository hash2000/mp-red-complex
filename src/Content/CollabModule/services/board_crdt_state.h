#pragma once
#include "Libs/Replica/crdt/crdt_state.h"

#include <QJsonObject>

/// CRDT-состояние доски: операции над элементами и связями.
class BoardCrdtState final : public ICrdtState {
public:
	explicit BoardCrdtState(QJsonObject initialState);

	bool validate(const ReplicaOp& op, bool remote,
		QString* error = nullptr) const override;
	bool apply(const ReplicaOp& op, QString* error = nullptr) override;
	QJsonObject snapshot() const override;
	bool restore(const QJsonObject& snapshot, QString* error = nullptr) override;
	quint64 revision() const override;

private:
	QJsonObject state;
	quint64 version = 0;
};
