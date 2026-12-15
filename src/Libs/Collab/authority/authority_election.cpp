#include "Libs/Collab/authority/authority_election.h"

#include <QtGlobal>

AuthorityElection::AuthorityElection(const AuthorityTimings& timings)
	: cfg(timings) {
}

void AuthorityElection::setTimings(const AuthorityTimings& timings) {
	cfg = timings;
}

bool AuthorityElection::start(const QString& service,
	const QVector<AuthoritySuccessor>& successors, const QStringList& members,
	quint64 currentEpoch, qint64 nowMs) {
	serviceName = service;
	memberList = members;
	eligible.clear();
	QVector<AuthoritySuccessor> cold;
	for (const auto& successor : successors) {
		if (!successor.connected) {
			continue;
		}
		if (successor.hot) {
			eligible.append(successor);
		}
		else {
			cold.append(successor);
		}
	}
	eligible += cold;

	epochValue = currentEpoch;
	candidateIndex = eligible.isEmpty() ? -1 : 0;
	attemptValue = 0;
	running = false;
	elected = false;
	noQuorum = false;
	voteList.clear();
	candidateName.clear();
	currentClaim = AuthorityClaim{};
	if (eligible.isEmpty()) {
		noQuorum = true;
		return false;
	}
	attemptValue = 1;
	running = true;
	issueClaim(nowMs);
	return true;
}

void AuthorityElection::issueClaim(qint64 nowMs) {
	candidateName = eligible.at(candidateIndex).id;
	epochValue++;
	currentClaim = AuthorityClaim{};
	currentClaim.service = serviceName;
	currentClaim.epoch = epochValue;
	currentClaim.candidate = candidateName;
	currentClaim.members = memberList;
	currentClaim.createdAtMs = nowMs;
	claimTimeMs = nowMs;
	voteList.clear();
	voteList.append(candidateName);
	running = true;
	elected = false;
}

const AuthorityClaim& AuthorityElection::claim() const {
	return currentClaim;
}

bool AuthorityElection::vote(const QString& voter, qint64) {
	if (!running || elected || noQuorum) {
		return elected;
	}
	if (!memberList.isEmpty() && !memberList.contains(voter)) {
		return false;
	}
	if (voteList.contains(voter)) {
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

void AuthorityElection::tick(qint64 nowMs) {
	if (!running) {
		return;
	}
	if (nowMs - claimTimeMs < cfg.electionTimeoutMs) {
		return;
	}
	if (attemptValue < cfg.maxAttempts) {
		attemptValue++;
		issueClaim(nowMs);
		return;
	}
	if (candidateIndex + 1 < eligible.size()) {
		candidateIndex++;
		attemptValue = 1;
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

QString AuthorityElection::leader() const {
	return elected ? candidateName : QString();
}

QString AuthorityElection::candidate() const {
	return candidateName;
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

QVector<AuthoritySuccessor> AuthorityElection::successors() const {
	return eligible;
}

QStringList AuthorityElection::votes() const {
	return voteList;
}

int AuthorityElection::quorumSize() const {
	return memberList.isEmpty() ? 1 : memberList.size() / 2 + 1;
}

bool AuthorityElection::claimBeats(const AuthorityClaim& incoming,
	const AuthorityClaim& current) {
	if (incoming.epoch != current.epoch) {
		return incoming.epoch > current.epoch;
	}
	if (incoming.candidate == current.candidate) {
		return false;
	}
	return incoming.candidate < current.candidate;
}
