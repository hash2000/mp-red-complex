#include "Libs/Collab/authority/authority_voter.h"
#include "Libs/Collab/authority/authority_util.h"

const AuthorityVoterSnapshot& AuthorityVoter::snapshot() const {
	return current;
}

void AuthorityVoter::setSnapshot(const AuthorityVoterSnapshot& value) {
	current = value;
}

void AuthorityVoter::recordObservedEpoch(quint64 epoch) {
	if (epoch > current.maxSeenEpoch) {
		current.maxSeenEpoch = epoch;
	}
}

bool AuthorityVoter::recordSelfVote(const QString& selfPeerId, quint64 epoch,
	const QString& termNonce) {
	const QString self = AuthorityIds::peerKey(selfPeerId);
	if (self.isEmpty() || epoch == 0 || termNonce.trimmed().isEmpty()) {
		return false;
	}
	if (current.lastVotedEpoch != 0 && current.lastVotedEpoch == epoch
		&& current.votedCandidatePeerId != self) {
		return false;
	}
	current.maxSeenEpoch = qMax(current.maxSeenEpoch, epoch);
	current.lastVotedEpoch = epoch;
	current.votedCandidatePeerId = self;
	current.votedTermNonce = termNonce.trimmed();
	return true;
}

int AuthorityVoter::quorumForMembers(int memberCount) {
	return memberCount > 0 ? memberCount / 2 + 1 : 0;
}

AuthorityVoteDecision AuthorityVoter::vote(const QString& candidatePeerId,
	quint64 epoch, const QString& termNonce, const QString& candidateSubject,
	const QString& selfPeerId, const QStringList& knownMembers,
	const QStringList& allowedCandidateSubjects) {
	if (termNonce.trimmed().isEmpty()) {
		return { false, false, QStringLiteral("no-nonce") };
	}
	const QString candidate = AuthorityIds::peerKey(candidatePeerId);
	const QString self = AuthorityIds::peerKey(selfPeerId);
	if (candidate.isEmpty() || !AuthorityIds::isCanonicalPeerHex(candidate)) {
		return { false, false, QStringLiteral("bad-candidate") };
	}

	if (epoch == 0 || epoch < current.maxSeenEpoch) {
		return { false, false, QStringLiteral("stale-epoch") };
	}
	if (current.lastVotedEpoch != 0 && current.lastVotedEpoch == epoch) {
		if (current.votedCandidatePeerId == candidate
			&& current.votedTermNonce == termNonce.trimmed()) {
			return { true, true, QStringLiteral("repeat-vote") };
		}
		return { false, false, QStringLiteral("already-voted") };
	}

	bool candidateAllowed = false;
	for (const QString& allowed : allowedCandidateSubjects) {
		if (AuthorityIds::sameSuccessorSubject(allowed, candidateSubject)) {
			candidateAllowed = true;
			break;
		}
	}
	if (!candidateAllowed) {
		return { false, false, QStringLiteral("not-candidate") };
	}

	bool selfInMembers = false;
	if (!self.isEmpty() && AuthorityIds::isCanonicalPeerHex(self)) {
		for (const QString& member : knownMembers) {
			if (AuthorityIds::peerKey(member) == self) {
				selfInMembers = true;
				break;
			}
		}
	}
	if (!selfInMembers) {
		return { false, false, QStringLiteral("not-member") };
	}

	current.maxSeenEpoch = qMax(current.maxSeenEpoch, epoch);
	current.lastVotedEpoch = epoch;
	current.votedCandidatePeerId = candidate;
	current.votedTermNonce = termNonce.trimmed();
	return { true, false, QStringLiteral("ok") };
}
