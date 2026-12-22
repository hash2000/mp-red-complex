#include "Libs/Replica/in_memory/in_memory_stores.h"

#include <algorithm>
#include <utility>

bool InMemoryOperationStore::append(const ReplicaOp& op, QString* error) {
	if (op.id.isEmpty() || op.streamId.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Операция без id или stream.");
		}
		return false;
	}
	if (indexes.contains(op.id)) {
		return true;
	}
	indexes.insert(op.id, operations.size());
	operations.append(op);
	return true;
}

bool InMemoryOperationStore::contains(const QString& opId) const {
	return indexes.contains(opId);
}

bool InMemoryOperationStore::setServerSeq(const QString& opId,
	quint64 serverSeq, QString* error) {
	const auto it = indexes.constFind(opId);
	if (it == indexes.constEnd()) {
		if (error) {
			*error = QStringLiteral("Операция не найдена.");
		}
		return false;
	}
	operations[it.value()].serverSeq = serverSeq;
	return true;
}

bool InMemoryOperationStore::loadSince(const QString& streamId,
	quint64 afterServerSeq, QVector<ReplicaOp>* out,
	QString* error) const {
	if (!out) {
		if (error) {
			*error = QStringLiteral("Не задан приёмник операций.");
		}
		return false;
	}
	out->clear();
	for (const auto& op : operations) {
		if (op.streamId == streamId && op.serverSeq > afterServerSeq) {
			out->append(op);
		}
	}
	std::sort(out->begin(), out->end(),
		[](const ReplicaOp& left, const ReplicaOp& right) {
			return left.serverSeq < right.serverSeq;
		});
	return true;
}

bool InMemoryOperationStore::loadAll(const QString& streamId,
	QVector<ReplicaOp>* out, QString* error) const {
	if (!out) {
		if (error) {
			*error = QStringLiteral("Не задан приёмник операций.");
		}
		return false;
	}
	out->clear();
	for (const auto& op : operations) {
		if (op.streamId == streamId) {
			out->append(op);
		}
	}
	std::sort(out->begin(), out->end(),
		[](const ReplicaOp& left, const ReplicaOp& right) {
			return left.serverSeq < right.serverSeq;
		});
	return true;
}

bool InMemoryOperationStore::clearBefore(const QString& streamId,
	quint64 serverSeq, QString*) {
	QVector<ReplicaOp> kept;
	for (const auto& op : operations) {
		if (op.streamId != streamId || op.serverSeq >= serverSeq) {
			kept.append(op);
		}
	}
	operations = std::move(kept);
	indexes.clear();
	for (int i = 0; i < operations.size(); i++) {
		indexes.insert(operations.at(i).id, i);
	}
	return true;
}

quint64 InMemoryOperationStore::lastServerSeq(const QString& streamId) const {
	quint64 last = 0;
	for (const auto& op : operations) {
		if (op.streamId == streamId) {
			last = std::max(last, op.serverSeq);
		}
	}
	return last;
}

bool InMemorySnapshotStore::save(const ReplicaSnapshot& snapshot,
	QString* error) {
	if (snapshot.streamId.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Снапшот без stream.");
		}
		return false;
	}
	snapshots.insert(snapshot.streamId, snapshot);
	return true;
}

std::optional<ReplicaSnapshot> InMemorySnapshotStore::load(
	const QString& streamId, QString*) const {
	const auto it = snapshots.constFind(streamId);
	if (it == snapshots.constEnd()) {
		return std::nullopt;
	}
	return it.value();
}

bool InMemorySnapshotStore::remove(const QString& streamId, QString*) {
	snapshots.remove(streamId);
	return true;
}
