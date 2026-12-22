#pragma once
#include "Libs/Replica/i_operation_store.h"
#include "Libs/Replica/i_replica_strategy.h"
#include "Libs/Replica/i_snapshot_store.h"
#include "Libs/Replica/replica/replica_sync.h"

#include <QObject>
#include <QSet>

#include <memory>

/// Общий движок репликации: журнал операций, снапшоты и доменная стратегия.
///
/// Engine не знает, чат это или доска. Он отвечает за порядок serverSeq,
/// дедупликацию, сохранение и вызов JournalStrategy/CrdtStrategy.
class ReplicaEngine final : public QObject {
	Q_OBJECT

public:
	ReplicaEngine(QString streamId, QString actor,
		std::unique_ptr<IOperationStore> operationStore,
		std::unique_ptr<ISnapshotStore> snapshotStore,
		std::unique_ptr<IReplicaStrategy> strategy,
		bool authoritative = false, QObject* parent = nullptr);
	~ReplicaEngine() override;

	QString streamId() const;
	QString actor() const;
	bool isAuthoritative() const;
	quint64 lastServerSeq() const;
	QVector<ReplicaOp> pendingOperations() const;
	IReplicaStrategy::Kind kind() const;

	/// Локальная операция: применяется сразу и остаётся в pending до ack.
	bool appendLocal(ReplicaOp op, QString* error = nullptr);
	/// Входящая операция. Повтор по id игнорируется.
	bool receive(const ReplicaOp& op, QString* error = nullptr);
	/// Подтверждение сервера для локальной операции.
	bool acknowledge(const QString& opId, quint64 serverSeq,
		QString* error = nullptr);

	/// Загрузить снапшот и хвост операций.
	bool load(QString* error = nullptr);
	/// Сохранить снапшот текущего состояния.
	bool saveSnapshot(QString* error = nullptr);
	/// Сохранить снапшот и удалить операции, которые он уже покрывает.
	bool compact(QString* error = nullptr);

	bool applySyncResponse(const ReplicaSyncResponse& response,
		QString* error = nullptr);
	/// Отправить все неподтверждённые операции через транспорт.
	bool flush(IReplicaTransport* transport, QString* error = nullptr);

signals:
	void operationProduced(const ReplicaOp& op);
	void operationApplied(const ReplicaOp& op);
	void snapshotSaved(quint64 revision);
	void errorOccurred(const QString& message);

private:
	bool fillLocalMetadata(ReplicaOp* op, QString* error);
	void applyToStrategy(const ReplicaOp& op);

	QString stream;
	QString actorId;
	bool authoritative = false;
	std::unique_ptr<IOperationStore> operations;
	std::unique_ptr<ISnapshotStore> snapshots;
	std::unique_ptr<IReplicaStrategy> strategy;
	quint64 localServerSeq = 0;
	quint64 localActorSeq = 0;
	QSet<QString> pending;
};
