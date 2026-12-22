#include "Libs/Replica/replica/replica_engine.h"
#include "Libs/Replica/in_memory/in_memory_stores.h"

#include <QDateTime>
#include <QUuid>

#include <algorithm>
#include <utility>

ReplicaEngine::ReplicaEngine(QString streamId, QString actor,
	std::unique_ptr<IOperationStore> operationStore,
	std::unique_ptr<ISnapshotStore> snapshotStore,
	std::unique_ptr<IReplicaStrategy> replicaStrategy, bool authoritative,
	QObject* parent)
	: QObject(parent)
	, stream(std::move(streamId))
	, actorId(std::move(actor))
	, authoritative(authoritative)
	, operations(std::move(operationStore))
	, snapshots(std::move(snapshotStore))
	, strategy(std::move(replicaStrategy)) {
	if (!operations) {
		operations = std::make_unique<InMemoryOperationStore>();
	}
}

ReplicaEngine::~ReplicaEngine() = default;

QString ReplicaEngine::streamId() const {
	return stream;
}

QString ReplicaEngine::actor() const {
	return actorId;
}

bool ReplicaEngine::isAuthoritative() const {
	return authoritative;
}

quint64 ReplicaEngine::lastServerSeq() const {
	return localServerSeq;
}

QVector<ReplicaOp> ReplicaEngine::pendingOperations() const {
	QVector<ReplicaOp> result;
	if (!operations) {
		return result;
	}
	QVector<ReplicaOp> all;
	if (operations->loadAll(stream, &all, nullptr)) {
		for (const auto& op : all) {
			if (pending.contains(op.id)) {
				result.append(op);
			}
		}
	}
	return result;
}

IReplicaStrategy::Kind ReplicaEngine::kind() const {
	return strategy ? strategy->kind() : IReplicaStrategy::Kind::Journal;
}

bool ReplicaEngine::fillLocalMetadata(ReplicaOp* op, QString* error) {
	if (!op || !strategy) {
		if (error) {
			*error = QStringLiteral("Движок реплики не настроен.");
		}
		return false;
	}
	if (op->id.isEmpty()) {
		op->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	}
	if (op->streamId.isEmpty()) {
		op->streamId = stream;
	}
	if (op->actor.isEmpty()) {
		op->actor = actorId;
	}
	if (op->createdAtMs == 0) {
		op->createdAtMs = QDateTime::currentMSecsSinceEpoch();
	}
	if (op->actorSeq == 0) {
		localActorSeq++;
		op->actorSeq = localActorSeq;
	}
	return true;
}

bool ReplicaEngine::appendLocal(ReplicaOp op, QString* error) {
	if (!fillLocalMetadata(&op, error)) {
		return false;
	}
	if (authoritative) {
		op.serverSeq = ++localServerSeq;
	}
	if (!strategy->validate(op, false, error)
		|| !strategy->apply(op, error)) {
		return false;
	}
	if (!operations->append(op, error)) {
		return false;
	}
	if (!authoritative) {
		pending.insert(op.id);
	}
	emit operationProduced(op);
	return true;
}

bool ReplicaEngine::receive(const ReplicaOp& op, QString* error) {
	if (!operations->contains(op.id)) {
		ReplicaOp applied = op;
		applied.streamId = stream;
		if (authoritative) {
			// Авторитетный узел не доверяет serverSeq клиента.
			applied.serverSeq = ++localServerSeq;
		}
		if (!strategy->validate(applied, true, error)) {
			return false;
		}
		if (!authoritative && (applied.serverSeq == 0
			|| applied.serverSeq <= localServerSeq)) {
			if (error) {
				*error = QStringLiteral("Некорректный serverSeq операции.");
			}
			return false;
		}
		if (!authoritative && strategy->kind() == IReplicaStrategy::Kind::Journal
			&& applied.serverSeq != localServerSeq + 1) {
			if (error) {
				*error = QStringLiteral(
					"Пропуск в журнале: ожидался serverSeq %1, получен %2.")
					.arg(localServerSeq + 1).arg(applied.serverSeq);
			}
			return false;
		}
		if (!strategy->apply(applied, error)
			|| !operations->append(applied, error)) {
			return false;
		}
		localServerSeq = qMax(localServerSeq, applied.serverSeq);
		emit operationApplied(applied);
		return true;
	}
	return true;
}

bool ReplicaEngine::acknowledge(const QString& opId, quint64 serverSeq,
	QString* error) {
	if (!operations->setServerSeq(opId, serverSeq, error)) {
		return false;
	}
	pending.remove(opId);
	localServerSeq = qMax(localServerSeq, serverSeq);
	return true;
}

bool ReplicaEngine::load(QString* error) {
	quint64 revision = 0;
	if (snapshots) {
		const auto snapshot = snapshots->load(stream, error);
		if (snapshot) {
			if (!strategy->restore(snapshot->state, error)) {
				return false;
			}
			revision = snapshot->revision;
			localServerSeq = qMax(localServerSeq, revision);
		}
	}
	QVector<ReplicaOp> tail;
	const bool loaded = revision == 0
		? operations->loadAll(stream, &tail, error)
		: operations->loadSince(stream, revision, &tail, error);
	if (!loaded) {
		return false;
	}
	for (const auto& op : tail) {
		if (!strategy->apply(op, error)) {
			return false;
		}
		localServerSeq = qMax(localServerSeq, op.serverSeq);
		if (op.actor == actorId) {
			localActorSeq = qMax(localActorSeq, op.actorSeq);
		}
	}
	return true;
}

bool ReplicaEngine::saveSnapshot(QString* error) {
	if (!snapshots || !strategy) {
		if (error) {
			*error = QStringLiteral("Хранилище снапшотов не настроено.");
		}
		return false;
	}
	ReplicaSnapshot snapshot;
	snapshot.streamId = stream;
	snapshot.revision = strategy->revision();
	snapshot.state = strategy->snapshot();
	snapshot.createdAtMs = QDateTime::currentMSecsSinceEpoch();
	if (!snapshots->save(snapshot, error)) {
		return false;
	}
	emit snapshotSaved(snapshot.revision);
	return true;
}

bool ReplicaEngine::compact(QString* error) {
	if (!saveSnapshot(error)) {
		return false;
	}
	const quint64 revision = localServerSeq;
	if (revision > 0 && !operations->clearBefore(stream, revision + 1, error)) {
		return false;
	}
	return true;
}

bool ReplicaEngine::applySyncResponse(const ReplicaSyncResponse& response,
	QString* error) {
	if (!response.streamId.isEmpty() && response.streamId != stream) {
		if (error) {
			*error = QStringLiteral("Ответ синхронизации другого потока.");
		}
		return false;
	}
	for (const auto& op : response.operations) {
		if (!receive(op, error)) {
			return false;
		}
	}
	return true;
}

bool ReplicaEngine::flush(IReplicaTransport* transport, QString* error) {
	if (!transport) {
		if (error) {
			*error = QStringLiteral("Транспорт не задан.");
		}
		return false;
	}
	for (const auto& op : pendingOperations()) {
		if (!transport->sendOperation(op, error)) {
			return false;
		}
	}
	return true;
}
