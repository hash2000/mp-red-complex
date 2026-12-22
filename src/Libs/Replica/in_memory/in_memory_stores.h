#pragma once
#include "Libs/Replica/i_operation_store.h"
#include "Libs/Replica/i_snapshot_store.h"

#include <QHash>

/// Простое хранилище для тестов, демонстраций и локального режима.
class InMemoryOperationStore final : public IOperationStore {
public:
	bool append(const ReplicaOp& op, QString* error = nullptr) override;
	bool contains(const QString& opId) const override;
	bool setServerSeq(const QString& opId, quint64 serverSeq,
		QString* error = nullptr) override;
	bool loadSince(const QString& streamId, quint64 afterServerSeq,
		QVector<ReplicaOp>* operations,
		QString* error = nullptr) const override;
	bool loadAll(const QString& streamId, QVector<ReplicaOp>* operations,
		QString* error = nullptr) const override;
	bool clearBefore(const QString& streamId, quint64 serverSeq,
		QString* error = nullptr) override;
	quint64 lastServerSeq(const QString& streamId) const override;

private:
	QVector<ReplicaOp> operations;
	QHash<QString, int> indexes;
};

class InMemorySnapshotStore final : public ISnapshotStore {
public:
	bool save(const ReplicaSnapshot& snapshot,
		QString* error = nullptr) override;
	std::optional<ReplicaSnapshot> load(const QString& streamId,
		QString* error = nullptr) const override;
	bool remove(const QString& streamId, QString* error = nullptr) override;

private:
	QHash<QString, ReplicaSnapshot> snapshots;
};
