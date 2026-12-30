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

QString authorityStatusName(AuthorityStatus status);

/// Заместитель: hot получает операции сразу, cold стартует только при отказе.
struct AuthoritySuccessor {
	QString id;
	QString subject;
	bool hot = true;
	bool connected = true;
	int priority = 0;
};

/// Таймауты вынесены в конфигурацию, чтобы тесты не ждали секундами.
/// Дефолты подобраны так, чтобы бюджет отказа до нового ведущего укладывался
/// в ≤ 10 с: failureMs (5 с) + electionTimeoutMs (2,5 с) + переподключение (~1 с).
struct AuthorityTimings {
	qint64 heartbeatIntervalMs = 1000;
	qint64 suspicionMs = 4000;
	qint64 failureMs = 5000;
	qint64 electionTimeoutMs = 2500;
	int maxAttempts = 3;
	qint64 coldDelayMs = 2000;
	qint64 campaignStaggerMs = 250;
	qint64 retryCooldownMs = 20000;
	qint64 transferPrepareTimeoutMs = 2000;
	qint64 handbackOfferTimeoutMs = 30000;
	qint64 reconnectTimeoutMs = 15000;
	qint64 disconnectGraceMs = 300;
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
	QString endpoint() const;
	void setEndpoint(const QString& endpoint);
	quint64 epoch() const;
	quint64 revision() const;
	QStringList members() const;
	QStringList successors() const;
	void setSuccessors(const QStringList& successors);
	AuthorityStatus status() const;
	void setStatus(AuthorityStatus status);
	QString reason() const;
	void setReason(const QString& reason);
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
	QString endpointName;
	QString pending;
	QString lastReason;
	quint64 epochValue = 0;
	quint64 revisionValue = 0;
	QStringList memberList;
	QStringList successorList;
	AuthorityStatus state = AuthorityStatus::NoLeader;
	qint64 lastHeartbeat = 0;
};
