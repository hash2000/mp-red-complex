#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>

/// Роль участника сервиса в иерархии полномочий.
enum class AuthorityRole {
	Owner,
	Admin,
	Successor,
	Member,
};

/// Состояние сервиса с точки зрения авторитета.
enum class AuthorityStatus {
	Running,
	Standby,
	Degraded,
	NoLeader,
};

/// Заместитель: hot получает операции сразу, cold стартует только при отказе.
struct AuthoritySuccessor {
	QString id;
	bool hot = true;
	bool connected = true;
};

/// Таймауты вынесены в конфигурацию, чтобы тесты не ждали секундами.
struct AuthorityTimings {
	qint64 heartbeatIntervalMs = 2000;
	qint64 suspicionMs = 6000;
	qint64 failureMs = 10000;
	qint64 electionTimeoutMs = 3000;
	int maxAttempts = 3;
};

/// Авторитет сервиса: владелец, ведущий, эпоха, состав и аренды.
class AuthorityState {
public:
	explicit AuthorityState(const AuthorityTimings& timings = {});

	const AuthorityTimings& timings() const;
	void setTimings(const AuthorityTimings& timings);

	QString service() const;
	void setService(const QString& service);
	QString owner() const;
	void setOwner(const QString& owner);
	QString leader() const;
	quint64 epoch() const;
	quint64 revision() const;
	QStringList members() const;
	QStringList successors() const;
	void setSuccessors(const QStringList& successors);
	AuthorityStatus status() const;
	void setStatus(AuthorityStatus status);
	qint64 lastHeartbeatMs() const;

	void setLeader(const QString& leader, quint64 epoch);
	/// Применить heartbeat ведущего; старая эпоха или проигравший при равной
	/// эпохе отклоняются (fencing).
	bool applyHeartbeat(const QString& leader, quint64 epoch, quint64 revision,
		const QStringList& members, qint64 nowMs);
	bool acceptEpoch(quint64 epoch) const;
	bool suspected(qint64 nowMs) const;
	bool failed(qint64 nowMs) const;
	qint64 millisecondsWithoutHeartbeat(qint64 nowMs) const;
	int quorumSize() const;

	/// Двухфазная передача полномочий.
	bool prepareTransfer(const QString& to, QString* error = nullptr);
	bool commitTransfer(qint64 nowMs);
	QString pendingTransfer() const;
	/// Возврат управления владельцу.
	bool handback(qint64 nowMs);
	/// authority-changed: большая эпоха важнее, меньшая отбрасывается.
	bool applyChanged(const QString& owner, const QString& leader, quint64 epoch,
		const QString& reason, qint64 nowMs);

	QJsonObject toJson() const;

private:
	AuthorityTimings cfg;
	QString serviceName;
	QString ownerName;
	QString leaderName;
	QString pending;
	QString lastReason;
	quint64 epochValue = 0;
	quint64 revisionValue = 0;
	QStringList memberList;
	QStringList successorList;
	AuthorityStatus state = AuthorityStatus::NoLeader;
	qint64 lastHeartbeat = 0;
};
