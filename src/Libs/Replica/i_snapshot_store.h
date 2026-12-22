#pragma once
#include <QJsonObject>
#include <QString>

#include <optional>

struct ReplicaSnapshot {
	QString streamId;
	quint64 revision = 0;
	QJsonObject state;
	qint64 createdAtMs = 0;
};

class ISnapshotStore {
public:
	virtual ~ISnapshotStore() = default;

	virtual bool save(const ReplicaSnapshot& snapshot,
		QString* error = nullptr) = 0;
	virtual std::optional<ReplicaSnapshot> load(const QString& streamId,
		QString* error = nullptr) const = 0;
	virtual bool remove(const QString& streamId,
		QString* error = nullptr) = 0;
};
