#include "Libs/Collab/locks/lock_registry.h"

#include <QtGlobal>

LockRegistry::LockRegistry(qint64 ttlMs) {
	setTtlMs(ttlMs);
}

void LockRegistry::setTtlMs(qint64 ttlMs) {
	ttl = qBound(qint64(1), ttlMs, qint64(600000));
}

qint64 LockRegistry::ttlMs() const {
	return ttl;
}

QString LockRegistry::keyFor(const QString& service, const QString& item) {
	return service + QLatin1Char('\n') + item;
}

qint64 LockRegistry::remaining(const LockLease& lease, qint64 nowMs) {
	return qMax<qint64>(0, lease.expiresAtMs - nowMs);
}

LockOutcome LockRegistry::acquire(const QString& service, const QString& item,
	const QString& holder, quint64 seq, qint64 nowMs) {
	const QString key = keyFor(service, item);
	auto it = entries.find(key);
	if (it != entries.end() && it.value().expiresAtMs <= nowMs) {
		entries.erase(it);
		it = entries.end();
	}
	if (it == entries.end()) {
		LockLease lease;
		lease.service = service;
		lease.item = item;
		lease.holder = holder;
		lease.seq = seq;
		lease.expiresAtMs = nowMs + ttl;
		entries.insert(key, lease);
		LockOutcome outcome;
		outcome.status = LockStatus::Granted;
		outcome.lease = lease;
		outcome.remainingMs = ttl;
		return outcome;
	}

	LockOutcome outcome;
	outcome.lease = it.value();
	outcome.remainingMs = remaining(it.value(), nowMs);
	if (it.value().holder != holder) {
		outcome.status = LockStatus::Denied;
		return outcome;
	}
	if (seq != 0 && seq < it.value().seq) {
		outcome.status = LockStatus::Stale;
		return outcome;
	}
	it.value().seq = qMax(it.value().seq, seq);
	it.value().expiresAtMs = nowMs + ttl;
	outcome.status = LockStatus::Granted;
	outcome.lease = it.value();
	outcome.remainingMs = ttl;
	return outcome;
}

LockOutcome LockRegistry::renew(const QString& service, const QString& item,
	const QString& holder, quint64 seq, qint64 nowMs) {
	const QString key = keyFor(service, item);
	auto it = entries.find(key);
	LockOutcome outcome;
	if (it == entries.end() || it.value().expiresAtMs <= nowMs) {
		if (it != entries.end()) {
			entries.erase(it);
		}
		outcome.status = LockStatus::NotFound;
		return outcome;
	}
	outcome.lease = it.value();
	outcome.remainingMs = remaining(it.value(), nowMs);
	if (it.value().holder != holder) {
		outcome.status = LockStatus::Denied;
		return outcome;
	}
	if (seq != 0 && seq < it.value().seq) {
		outcome.status = LockStatus::Stale;
		return outcome;
	}
	it.value().seq = qMax(it.value().seq, seq);
	it.value().expiresAtMs = nowMs + ttl;
	outcome.status = LockStatus::Granted;
	outcome.lease = it.value();
	outcome.remainingMs = ttl;
	return outcome;
}

LockOutcome LockRegistry::release(const QString& service, const QString& item,
	const QString& holder) {
	const QString key = keyFor(service, item);
	const auto it = entries.constFind(key);
	LockOutcome outcome;
	if (it == entries.constEnd()) {
		outcome.status = LockStatus::NotFound;
		return outcome;
	}
	outcome.lease = it.value();
	if (it.value().holder != holder) {
		outcome.status = LockStatus::Denied;
		return outcome;
	}
	entries.remove(key);
	outcome.status = LockStatus::Released;
	return outcome;
}

LockOutcome LockRegistry::steal(const QString& service, const QString& item,
	const QString& holder, quint64 seq, qint64 nowMs) {
	const QString key = keyFor(service, item);
	LockOutcome outcome;
	const auto it = entries.constFind(key);
	if (it != entries.constEnd() && it.value().expiresAtMs > nowMs) {
		outcome.previousHolder = it.value().holder;
	}
	LockLease lease;
	lease.service = service;
	lease.item = item;
	lease.holder = holder;
	lease.seq = seq;
	lease.expiresAtMs = nowMs + ttl;
	entries.insert(key, lease);
	outcome.status = LockStatus::Granted;
	outcome.lease = lease;
	outcome.remainingMs = ttl;
	return outcome;
}

std::optional<LockLease> LockRegistry::lease(const QString& service,
	const QString& item, qint64 nowMs) const {
	const auto it = entries.constFind(keyFor(service, item));
	if (it == entries.constEnd() || it.value().expiresAtMs <= nowMs) {
		return std::nullopt;
	}
	return it.value();
}

QVector<LockLease> LockRegistry::leases(qint64 nowMs) const {
	QVector<LockLease> result;
	for (const auto& lease : entries) {
		if (lease.expiresAtMs > nowMs) {
			result.append(lease);
		}
	}
	return result;
}

int LockRegistry::expire(qint64 nowMs) {
	return takeExpired(nowMs).size();
}

QVector<LockLease> LockRegistry::takeExpired(qint64 nowMs) {
	QVector<LockLease> expired;
	int removed = 0;
	for (auto it = entries.begin(); it != entries.end();) {
		if (it.value().expiresAtMs <= nowMs) {
			expired.append(it.value());
			it = entries.erase(it);
			removed++;
		}
		else {
			++it;
		}
	}
	Q_UNUSED(removed);
	return expired;
}

void LockRegistry::clear(const QString& service) {
	if (service.isEmpty()) {
		entries.clear();
		return;
	}
	for (auto it = entries.begin(); it != entries.end();) {
		if (it.value().service == service) {
			it = entries.erase(it);
		}
		else {
			++it;
		}
	}
}

void LockRegistry::applyLease(const LockLease& lease) {
	entries.insert(keyFor(lease.service, lease.item), lease);
}
