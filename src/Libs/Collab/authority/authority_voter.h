#pragma once

#include <QString>
#include <QStringList>

struct AuthorityVoteDecision {
	bool accepted = false;
	bool duplicate = false;
	QString reason;
};

struct AuthorityVoterSnapshot {
	quint64 maxSeenEpoch = 0;
	quint64 lastVotedEpoch = 0;
	QString votedCandidatePeerId;
	QString votedTermNonce;
};

/// Журнал голосования одного узла для одного сервиса. Чистая логика без сети:
/// вызов `vote` обновляет состояние только при принятии голоса, вызывающий
/// обязан сохранить снимок `snapshot()` до отправки `ack` в сеть.
class AuthorityVoter {
public:
	const AuthorityVoterSnapshot& snapshot() const;
	void setSnapshot(const AuthorityVoterSnapshot& value);
	void recordObservedEpoch(quint64 epoch);
	bool recordSelfVote(const QString& selfPeerId, quint64 epoch,
		const QString& termNonce);

	AuthorityVoteDecision vote(const QString& candidatePeerId, quint64 epoch,
		const QString& termNonce, const QString& candidateSubject,
		const QString& selfPeerId, const QStringList& knownMembers,
		const QStringList& allowedCandidateSubjects);

	static int quorumForMembers(int memberCount);

private:
	AuthorityVoterSnapshot current;
};
