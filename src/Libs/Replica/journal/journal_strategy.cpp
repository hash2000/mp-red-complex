#include "Libs/Replica/journal/journal_strategy.h"

#include <QJsonArray>

IReplicaStrategy::Kind JournalStrategy::kind() const {
	return Kind::Journal;
}

bool JournalStrategy::validate(const ReplicaOp& op, bool remote,
	QString* error) const {
	if (op.id.isEmpty() || op.streamId.isEmpty() || op.type.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Операция журнала неполная.");
		}
		return false;
	}
	if (remote && op.serverSeq == 0) {
		if (error) {
			*error = QStringLiteral("Операция журнала без serverSeq.");
		}
		return false;
	}
	return true;
}

bool JournalStrategy::apply(const ReplicaOp& op, QString*) {
	items.append(op);
	return true;
}

QJsonObject JournalStrategy::snapshot() const {
	QJsonArray array;
	for (const auto& op : items) {
		array.append(op.toJson());
	}
	return QJsonObject{
		{ QStringLiteral("version"), 1 },
		{ QStringLiteral("kind"), QStringLiteral("journal") },
		{ QStringLiteral("items"), array },
	};
}

bool JournalStrategy::restore(const QJsonObject& snapshot, QString* error) {
	const QJsonArray array = snapshot.value(QStringLiteral("items")).toArray();
	QVector<ReplicaOp> loaded;
	for (const auto& value : array) {
		const ReplicaOp op = ReplicaOp::fromJson(value.toObject());
		if (op.id.isEmpty() || op.streamId.isEmpty()) {
			if (error) {
				*error = QStringLiteral("Некорректная операция в снапшоте.");
			}
			return false;
		}
		loaded.append(op);
	}
	items = std::move(loaded);
	return true;
}

quint64 JournalStrategy::revision() const {
	quint64 revision = 0;
	for (const auto& op : items) {
		revision = qMax(revision, op.serverSeq);
	}
	return revision;
}

const QVector<ReplicaOp>& JournalStrategy::entries() const {
	return items;
}
