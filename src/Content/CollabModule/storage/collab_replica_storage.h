#pragma once
#include "Libs/Replica/i_operation_store.h"
#include "Libs/Replica/i_snapshot_store.h"

#include <QPointer>

class DatabasesService;
class SQLiteConnection;

/// SQLite-хранилище общего журнала операций и снапшотов Collab.
class CollabReplicaStorage final : public IOperationStore,
	public ISnapshotStore {
public:
	explicit CollabReplicaStorage(DatabasesService* databases,
		QString databaseType = QStringLiteral("collab"),
		QString path = {});

	bool append(const ReplicaOp& op, QString* error = nullptr) override;
	bool contains(const QString& opId) const override;
	bool setServerSeq(const QString& opId, quint64 serverSeq,
		QString* error = nullptr) override;
	bool loadSince(const QString& streamId, quint64 afterServerSeq,
		QVector<ReplicaOp>* operations, QString* error = nullptr) const override;
	bool loadAll(const QString& streamId, QVector<ReplicaOp>* operations,
		QString* error = nullptr) const override;
	bool clearBefore(const QString& streamId, quint64 serverSeq,
		QString* error = nullptr) override;
	quint64 lastServerSeq(const QString& streamId) const override;

	bool save(const ReplicaSnapshot& snapshot, QString* error = nullptr) override;
	std::optional<ReplicaSnapshot> load(const QString& streamId,
		QString* error = nullptr) const override;
	bool remove(const QString& streamId, QString* error = nullptr) override;

private:
	SQLiteConnection* connection(QString* error) const;
	QPointer<DatabasesService> databases;
	QString databaseType;
	QString databasePath;
	mutable QString errorText;
};
