#include "Libs/Collab/board/board_replica.h"

QJsonObject BoardReplica::state() const {
	return value;
}

quint64 BoardReplica::revision() const {
	return revisionValue;
}

QString BoardReplica::author() const {
	return authorValue;
}

bool BoardReplica::isEmpty() const {
	return value.isEmpty();
}

bool BoardReplica::applyLocal(const QJsonObject& state, quint64 revision,
	const QString& author) {
	if (revision < revisionValue) {
		return false;
	}
	value = state;
	revisionValue = revision;
	authorValue = author;
	return true;
}

bool BoardReplica::applyRemote(const QJsonObject& state, quint64 revision,
	const QString& author) {
	if (revision < revisionValue) {
		return false;
	}
	if (revision == revisionValue && revisionValue > 0) {
		// При равной ревизии побеждает меньший автор; тот же автор не
		// перетирает уже принятое состояние.
		if (author >= authorValue) {
			return false;
		}
	}
	value = state;
	revisionValue = revision;
	authorValue = author;
	return true;
}
