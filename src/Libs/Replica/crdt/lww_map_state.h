#pragma once
#include "Libs/Replica/crdt/crdt_state.h"

#include <QHash>
#include <QJsonValue>

/// Простое LWW-отображение: last-writer-wins по логическим часам.
///
/// Подходит для позиции/размера карточки, где важна последняя запись,
/// а не сохранение всех параллельных значений. При равных часах побеждает
/// лексикографически меньший actor — детерминированное разрешение.
class LwwMapState final : public ICrdtState {
public:
	bool validate(const ReplicaOp& op, bool remote,
		QString* error = nullptr) const override;
	bool apply(const ReplicaOp& op, QString* error = nullptr) override;
	QJsonObject snapshot() const override;
	bool restore(const QJsonObject& snapshot, QString* error = nullptr) override;
	quint64 revision() const override;

private:
	struct Entry {
		QJsonValue value;
		quint64 clock = 0;
		QString actor;
	};

	QHash<QString, Entry> entries;
	quint64 version = 0;
};
