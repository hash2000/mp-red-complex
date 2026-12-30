#include "Libs/Collab/authority/authority_election.h"
#include "Libs/Collab/authority/authority_util.h"
#include "Libs/Collab/authority/authority_voter.h"

#include <QRandomGenerator>
#include <QtGlobal>

#include <algorithm>

namespace {

QString makeTermNonce(qint64 nowMs) {
	const quint64 randomPart = QRandomGenerator::system()->generate64();
	return QStringLiteral("%1%2")
		.arg(QString::number(static_cast<qulonglong>(nowMs), 16))
		.arg(QString::number(randomPart, 16).left(16))
		.left(32);
}

} // namespace

AuthorityElection::AuthorityElection(const AuthorityTimings& timings)
	: cfg(timings) {
}

void AuthorityElection::setTimings(const AuthorityTimings& timings) {
	cfg = timings;
}

const AuthorityTimings& AuthorityElection::timings() const {
	return cfg;
}

bool AuthorityElection::startCampaign(const QString& service,
	const QString& selfCandidatePeerId, const QStringList& members,
	quint64 currentEpoch, qint64 nowMs, qint64 initialDelayMs) {
	serviceName = service;
	selfCandidate = AuthorityIds::peerKey(selfCandidatePeerId);
	memberList.clear();
	for (const QString& member : members) {
		const QString key = AuthorityIds::peerKey(member);
		if (!key.isEmpty() && !memberList.contains(key)) {
			memberList.append(key);
		}
	}
	memberList.sort();

	epochValue = currentEpoch;
	attemptValue = 0;
	running = false;
	claimIssued = false;
	elected = false;
	noQuorum = false;
	voteList.clear();
	currentClaim = AuthorityClaim{};

	if (selfCandidate.isEmpty() || memberList.isEmpty()) {
		noQuorum = true;
		return false;
	}

	running = true;
	startAfterMs = nowMs + qMax<qint64>(0, initialDelayMs);
	if (initialDelayMs <= 0) {
		issueClaim(nowMs);
	}
	return true;
}

void AuthorityElection::stopCampaign() {
	running = false;
	claimIssued = false;
	currentClaim.termNonce.clear();
}

bool AuthorityElection::noteHigherEpochClaim(quint64 epoch, qint64) {
	if (epoch <= epochValue) {
		return false;
	}
	epochValue = epoch;
	stopCampaign();
	return true;
}

void AuthorityElection::issueClaim(qint64 nowMs) {
	attemptValue++;
	epochValue++;
	currentClaim = AuthorityClaim{};
	currentClaim.service = serviceName;
	currentClaim.candidate = selfCandidate;
	currentClaim.epoch = epochValue;
	currentClaim.members = memberList;
	currentClaim.termNonce = makeTermNonce(nowMs);
	currentClaim.createdAtMs = nowMs;
	claimTimeMs = nowMs;
	claimIssued = true;
	voteList.clear();
	if (memberList.contains(selfCandidate)) {
		voteList.append(selfCandidate);
	}
	running = true;
}

const AuthorityClaim& AuthorityElection::claim() const {
	return currentClaim;
}

QString AuthorityElection::termNonce() const {
	return currentClaim.termNonce;
}

bool AuthorityElection::onAck(const QString& voterPeerId, quint64 epoch,
	const QString& nonce, bool accepted, qint64) {
	if (!running || elected || noQuorum || !accepted || !claimIssued) {
		return elected;
	}
	if (epoch != epochValue || nonce != currentClaim.termNonce) {
		return false;
	}
	const QString voter = AuthorityIds::peerKey(voterPeerId);
	if (voter.isEmpty() || !memberList.contains(voter) || voteList.contains(voter)) {
		return false;
	}
	voteList.append(voter);
	if (quorumSize() > 0 && voteList.size() >= quorumSize()) {
		elected = true;
		running = false;
		return true;
	}
	return false;
}

bool AuthorityElection::vote(const QString& voter, qint64 nowMs) {
	return onAck(voter, epochValue, currentClaim.termNonce, true, nowMs);
}

void AuthorityElection::tick(qint64 nowMs) {
	if (!running || elected || noQuorum) {
		return;
	}
	if (!claimIssued) {
		if (nowMs >= startAfterMs) {
			attemptValue = 0;
			issueClaim(nowMs);
		}
		return;
	}
	if (nowMs - claimTimeMs < cfg.electionTimeoutMs) {
		return;
	}
	if (attemptValue < qMax(1, cfg.maxAttempts)) {
		issueClaim(nowMs);
		return;
	}
	running = false;
	elected = false;
	noQuorum = true;
}

bool AuthorityElection::isRunning() const {
	return running;
}

bool AuthorityElection::isElected() const {
	return elected;
}

bool AuthorityElection::isNoQuorum() const {
	return noQuorum;
}

bool AuthorityElection::isClaimIssued() const {
	return claimIssued;
}

QString AuthorityElection::leader() const {
	return elected ? candidate() : QString();
}

QString AuthorityElection::candidate() const {
	return selfCandidate;
}

quint64 AuthorityElection::epoch() const {
	return epochValue;
}

int AuthorityElection::attempt() const {
	return attemptValue;
}

QStringList AuthorityElection::members() const {
	return memberList;
}

QStringList AuthorityElection::votes() const {
	return voteList;
}

int AuthorityElection::quorumSize() const {
	return AuthorityVoter::quorumForMembers(memberList.size());
}

QVector<AuthoritySuccessor> AuthorityElection::orderedCandidates(
	const QVector<AuthoritySuccessor>& successors) {
	QVector<AuthoritySuccessor> connected;
	for (const auto& successor : successors) {
		if (!successor.connected) {
			continue;
		}
		connected.append(successor);
	}
	std::stable_sort(connected.begin(), connected.end(),
		[](const AuthoritySuccessor& a, const AuthoritySuccessor& b) {
			if (a.hot != b.hot) {
				return a.hot > b.hot;
			}
			if (a.priority != b.priority) {
				return a.priority < b.priority;
			}
			return a.id < b.id;
		});
	return connected;
}

qint64 AuthorityElection::priorityBackoffMs(const QString& selfCandidateId,
	const QVector<AuthoritySuccessor>& orderedEligible, qint64 baseDelayMs,
	qint64 staggerMs, qint64 coldDelayMs) {
	const QString selfKey = AuthorityIds::peerKey(selfCandidateId);
	for (int index = 0; index < orderedEligible.size(); ++index) {
		const auto& candidate = orderedEligible.at(index);
		const QString candidateId = AuthorityIds::peerKey(candidate.id);
		const bool matches = candidateId == selfKey
			|| (!candidate.subject.isEmpty()
				&& AuthorityIds::sameSuccessorSubject(candidate.subject, selfCandidateId));
		if (matches) {
			return qMax<qint64>(0, baseDelayMs)
				+ index * qMax<qint64>(0, staggerMs)
				+ (candidate.hot ? 0 : qMax<qint64>(0, coldDelayMs));
		}
	}
	return -1;
}

bool AuthorityElection::claimBeats(const AuthorityClaim& incoming,
	const AuthorityClaim& current) {
	if (incoming.epoch != current.epoch) {
		return incoming.epoch > current.epoch;
	}
	if (incoming.candidate == current.candidate) {
		return false;
	}
	return AuthorityIds::peerKey(incoming.candidate)
		< AuthorityIds::peerKey(current.candidate);
}
