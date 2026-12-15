#pragma once
#include <QHash>
#include <QString>
#include <QVector>

#include <optional>

/// Аренда блокировки: право менять объект до истечения TTL.
struct LockLease {
	QString service;
	QString item;
	QString holder;
	quint64 seq = 0;
	qint64 expiresAtMs = 0;
};

enum class LockStatus {
	Granted,
	Denied,
	Stale,
	Released,
	NotFound,
};

/// Результат операции с арендой: при отказе содержит держателя и остаток.
struct LockOutcome {
	LockStatus status = LockStatus::Denied;
	LockLease lease;
	qint64 remainingMs = 0;
	QString previousHolder;
};

/// Аренды блокировок с TTL, latest-wins по seq и принудительным отбором.
/// Время передаётся снаружи (монотонные миллисекунды), чтобы тесты не ждали.
class LockRegistry {
public:
	static constexpr qint64 kDefaultTtlMs = 10000;

	explicit LockRegistry(qint64 ttlMs = kDefaultTtlMs);

	void setTtlMs(qint64 ttlMs);
	qint64 ttlMs() const;

	LockOutcome acquire(const QString& service, const QString& item,
		const QString& holder, quint64 seq, qint64 nowMs);
	LockOutcome renew(const QString& service, const QString& item,
		const QString& holder, quint64 seq, qint64 nowMs);
	LockOutcome release(const QString& service, const QString& item,
		const QString& holder);
	LockOutcome steal(const QString& service, const QString& item,
		const QString& holder, quint64 seq, qint64 nowMs);

	std::optional<LockLease> lease(const QString& service, const QString& item,
		qint64 nowMs) const;
	QVector<LockLease> leases(qint64 nowMs) const;
	QVector<LockLease> takeExpired(qint64 nowMs);
	int expire(qint64 nowMs);
	/// Аннулировать все аренды (например, при смене эпохи авторитета).
	void clear(const QString& service = {});
	/// Применить аренду, полученную от ведущего (зеркало у гостя).
	void applyLease(const LockLease& lease);

private:
	static QString keyFor(const QString& service, const QString& item);
	static qint64 remaining(const LockLease& lease, qint64 nowMs);

	qint64 ttl = kDefaultTtlMs;
	QHash<QString, LockLease> entries;
};
