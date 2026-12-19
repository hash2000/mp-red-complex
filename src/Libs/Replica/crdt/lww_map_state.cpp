#include "Libs/Replica/crdt/lww_map_state.h"

#include <QJsonObject>

bool LwwMapState::validate(const ReplicaOp& op, bool remote,
	QString* error) const {
	if (op.type != QStringLiteral("set")) {
		if (error) {
			*error = QStringLiteral("LWW ожидает операцию set.");
		}
		return false;
	}
	if (op.payload.value(QStringLiteral("key")).toString().isEmpty()) {
		if (error) {
			*error = QStringLiteral("LWW-операция без key.");
		}
		return false;
	}
	if (remote && op.serverSeq == 0) {
		if (error) {
			*error = QStringLiteral("LWW-операция без serverSeq.");
		}
		return false;
	}
	return true;
}

bool LwwMapState::apply(const ReplicaOp& op, QString*) {
	const QString key = op.payload.value(QStringLiteral("key")).toString();
	const quint64 clock = op.clock != 0
		? op.clock
		: static_cast<quint64>(
			op.payload.value(QStringLiteral("clock")).toInteger());
	const auto existing = entries.constFind(key);
	if (existing != entries.constEnd()) {
		if (clock < existing->clock) {
			return true;
		}
		if (clock == existing->clock && op.actor >= existing->actor) {
			return true;
		}
	}
	Entry entry;
	entry.value = op.payload.value(QStringLiteral("value"));
	entry.clock = clock;
	entry.actor = op.actor;
	entries.insert(key, entry);
	version++;
	return true;
}

QJsonObject LwwMapState::snapshot() const {
	QJsonObject values;
	QJsonObject clocks;
	QJsonObject actors;
	for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
		values.insert(it.key(), it.value().value);
		clocks.insert(it.key(), static_cast<qint64>(it.value().clock));
		actors.insert(it.key(), it.value().actor);
	}
	return QJsonObject{
		{ QStringLiteral("version"), 1 },
		{ QStringLiteral("kind"), QStringLiteral("lww-map") },
		{ QStringLiteral("values"), values },
		{ QStringLiteral("clocks"), clocks },
		{ QStringLiteral("actors"), actors },
	};
}

bool LwwMapState::restore(const QJsonObject& snapshot, QString* error) {
	if (!snapshot.contains(QStringLiteral("values"))) {
		if (error) {
			*error = QStringLiteral("Снапшот LWW без values.");
		}
		return false;
	}
	entries.clear();
	const QJsonObject values = snapshot.value(QStringLiteral("values")).toObject();
	const QJsonObject clocks = snapshot.value(QStringLiteral("clocks")).toObject();
	const QJsonObject actors = snapshot.value(QStringLiteral("actors")).toObject();
	for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
		Entry entry;
		entry.value = it.value();
		entry.clock = static_cast<quint64>(
			clocks.value(it.key()).toInteger());
		entry.actor = actors.value(it.key()).toString();
		entries.insert(it.key(), entry);
	}
	version++;
	return true;
}

quint64 LwwMapState::revision() const {
	return version;
}
