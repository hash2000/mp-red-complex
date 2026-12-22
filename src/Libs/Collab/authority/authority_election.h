#pragma once
#include "Libs/Collab/authority/authority_state.h"

#include <QString>
#include <QStringList>
#include <QVector>

/// Заявка на лидерство в эпохе.
struct AuthorityClaim {
	QString service;
	quint64 epoch = 0;
	QString candidate;
	QStringList members;
	QString signature;
	qint64 createdAtMs = 0;
};

/// Выборы заместителя: первый подключённый hot-кандидат, повторы с большей
/// эпохой, затем следующий заместитель. Подтверждения считаются по кворуму
/// состава последнего heartbeat. Время передаётся снаружи.
class AuthorityElection {
public:
	explicit AuthorityElection(const AuthorityTimings& timings = {});

	void setTimings(const AuthorityTimings& timings);
	bool start(const QString& service,
		const QVector<AuthoritySuccessor>& successors,
		const QStringList& members, quint64 currentEpoch, qint64 nowMs);

	const AuthorityClaim& claim() const;
	bool vote(const QString& voter, qint64 nowMs);
	void tick(qint64 nowMs);

	bool isRunning() const;
	bool isElected() const;
	bool isNoQuorum() const;
	QString leader() const;
	QString candidate() const;
	quint64 epoch() const;
	int attempt() const;
	QStringList members() const;
	QVector<AuthoritySuccessor> successors() const;
	QStringList votes() const;
	int quorumSize() const;

	/// При равной эпохе побеждает меньший peerId.
	static bool claimBeats(const AuthorityClaim& incoming,
		const AuthorityClaim& current);

private:
	void issueClaim(qint64 nowMs);

	AuthorityTimings cfg;
	QString serviceName;
	QString candidateName;
	QStringList memberList;
	QVector<AuthoritySuccessor> eligible;
	QStringList voteList;
	AuthorityClaim currentClaim;
	quint64 epochValue = 0;
	int candidateIndex = -1;
	int attemptValue = 0;
	qint64 claimTimeMs = 0;
	bool running = false;
	bool elected = false;
	bool noQuorum = false;
};
