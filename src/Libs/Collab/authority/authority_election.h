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
	QString termNonce;
	QString signature;
	qint64 createdAtMs = 0;
};

/// Движок кампании одного кандидата (узел выдвигает сам себя). Порядок «сначала
/// hot, потом cold» и разрешение гонок задаются детерминированной задержкой
/// старта `priorityBackoffMs` и одноразовым голосом без переголосования в эпохе.
class AuthorityElection {
public:
	explicit AuthorityElection(const AuthorityTimings& timings = {});

	void setTimings(const AuthorityTimings& timings);
	const AuthorityTimings& timings() const;

	bool startCampaign(const QString& service, const QString& selfCandidatePeerId,
		const QStringList& members, quint64 currentEpoch, qint64 nowMs,
		qint64 initialDelayMs = 0);
	void stopCampaign();
	/// Отметить чужой claim с большей эпохой: наша кампания уступает и останавливается.
	bool noteHigherEpochClaim(quint64 epoch, qint64 nowMs);

	bool onAck(const QString& voterPeerId, quint64 epoch, const QString& termNonce,
		bool accepted, qint64 nowMs);
	bool vote(const QString& voter, qint64 nowMs);
	void tick(qint64 nowMs);

	bool isRunning() const;
	bool isElected() const;
	bool isNoQuorum() const;
	bool isClaimIssued() const;
	QString leader() const;
	QString candidate() const;
	QString termNonce() const;
	quint64 epoch() const;
	int attempt() const;
	QStringList members() const;
	QStringList votes() const;
	int quorumSize() const;

	const AuthorityClaim& claim() const;
	static QVector<AuthoritySuccessor> orderedCandidates(
		const QVector<AuthoritySuccessor>& successors);
	/// Задержка старта кандидата: -1, если кандидат в списке недоступных/не участвует.
	static qint64 priorityBackoffMs(const QString& selfCandidateId,
		const QVector<AuthoritySuccessor>& orderedEligible, qint64 baseDelayMs,
		qint64 staggerMs, qint64 coldDelayMs);

	/// При равной эпохе побеждает меньший peerId (только для сравнения/отсева, не для смены голоса).
	static bool claimBeats(const AuthorityClaim& incoming,
		const AuthorityClaim& current);

private:
	void issueClaim(qint64 nowMs);

	AuthorityTimings cfg;
	QString serviceName;
	QString selfCandidate;
	QStringList memberList;
	QStringList voteList;
	AuthorityClaim currentClaim;
	quint64 epochValue = 0;
	int attemptValue = 0;
	qint64 startAfterMs = 0;
	qint64 claimTimeMs = 0;
	bool running = false;
	bool claimIssued = false;
	bool elected = false;
	bool noQuorum = false;
};
