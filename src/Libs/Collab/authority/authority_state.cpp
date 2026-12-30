#include "Libs/Collab/authority/authority_state.h"
#include "Libs/Collab/authority/authority_util.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QtGlobal>

QString authorityStatusName(AuthorityStatus status) {
	switch (status) {
	case AuthorityStatus::Running:
		return QStringLiteral("running");
	case AuthorityStatus::Standby:
		return QStringLiteral("standby");
	case AuthorityStatus::Degraded:
		return QStringLiteral("degraded");
	case AuthorityStatus::NoLeader:
		return QStringLiteral("no-leader");
	}
	return QStringLiteral("no-leader");
}

AuthorityState::AuthorityState(const AuthorityTimings& timings)
	: cfg(timings) {
}

const AuthorityTimings& AuthorityState::timings() const {
	return cfg;
}

void AuthorityState::setTimings(const AuthorityTimings& timings) {
	cfg = timings;
}

QString AuthorityState::service() const {
	return serviceName;
}

void AuthorityState::setService(const QString& service) {
	serviceName = service;
}

QString AuthorityState::owner() const {
	return ownerName;
}

void AuthorityState::setOwner(const QString& owner) {
	ownerName = owner;
}

QString AuthorityState::leader() const {
	return leaderName;
}

QString AuthorityState::endpoint() const {
	return endpointName;
}

void AuthorityState::setEndpoint(const QString& endpoint) {
	endpointName = endpoint;
}

quint64 AuthorityState::epoch() const {
	return epochValue;
}

quint64 AuthorityState::revision() const {
	return revisionValue;
}

QStringList AuthorityState::members() const {
	return memberList;
}

QStringList AuthorityState::successors() const {
	return successorList;
}

void AuthorityState::setSuccessors(const QStringList& successors) {
	successorList = successors;
}

AuthorityStatus AuthorityState::status() const {
	return state;
}

void AuthorityState::setStatus(AuthorityStatus status) {
	state = status;
}

QString AuthorityState::reason() const {
	return lastReason;
}

void AuthorityState::setReason(const QString& reason) {
	lastReason = reason;
}

qint64 AuthorityState::lastHeartbeatMs() const {
	return lastHeartbeat;
}

void AuthorityState::setLeader(const QString& leader, quint64 epoch) {
	if (epoch < epochValue) {
		return;
	}
	epochValue = epoch;
	leaderName = AuthorityIds::peerKey(leader);
	state = leader.isEmpty() ? AuthorityStatus::NoLeader : AuthorityStatus::Running;
}

bool AuthorityState::acceptEpoch(quint64 epoch) const {
	return epoch >= epochValue;
}

bool AuthorityState::applyHeartbeat(const QString& leader, quint64 epoch,
	quint64 revision, const QStringList& members, qint64 nowMs) {
	const QString leaderKey = AuthorityIds::peerKey(leader);
	if (epoch < epochValue) {
		return false;
	}
	if (epoch == epochValue && !leaderName.isEmpty() && leaderKey != leaderName
		&& leaderKey > leaderName) {
		return false;
	}
	epochValue = epoch;
	leaderName = leaderKey;
	revisionValue = qMax(revisionValue, revision);
	memberList.clear();
	for (const QString& member : members) {
		const QString key = AuthorityIds::peerKey(member);
		if (!key.isEmpty() && !memberList.contains(key)) {
			memberList.append(key);
		}
	}
	memberList.sort();
	lastHeartbeat = nowMs;
	state = leaderKey.isEmpty() ? AuthorityStatus::NoLeader : AuthorityStatus::Running;
	return true;
}

bool AuthorityState::suspected(qint64 nowMs) const {
	const qint64 elapsed = millisecondsWithoutHeartbeat(nowMs);
	return lastHeartbeat > 0 && elapsed >= cfg.suspicionMs && elapsed < cfg.failureMs;
}

bool AuthorityState::failed(qint64 nowMs) const {
	return lastHeartbeat > 0
		&& millisecondsWithoutHeartbeat(nowMs) >= cfg.failureMs;
}

qint64 AuthorityState::millisecondsWithoutHeartbeat(qint64 nowMs) const {
	if (lastHeartbeat <= 0) {
		return 0;
	}
	return qMax<qint64>(0, nowMs - lastHeartbeat);
}

int AuthorityState::quorumSize() const {
	return memberList.isEmpty() ? 0 : memberList.size() / 2 + 1;
}

bool AuthorityState::prepareTransfer(const QString& to, QString* error) {
	if (to.trimmed().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не выбран новый ведущий.");
		}
		return false;
	}
	if (!successorList.isEmpty() && !successorList.contains(to)) {
		if (error) {
			*error = QStringLiteral("Участник %1 не является заместителем.")
				.arg(to);
		}
		return false;
	}
	pending = to;
	lastReason = QStringLiteral("transfer");
	return true;
}

bool AuthorityState::commitTransfer(qint64 nowMs) {
	if (pending.isEmpty()) {
		return false;
	}
	leaderName = AuthorityIds::peerKey(pending);
	pending.clear();
	epochValue++;
	lastHeartbeat = nowMs;
	state = AuthorityStatus::Running;
	lastReason = QStringLiteral("transfer");
	return true;
}

QString AuthorityState::pendingTransfer() const {
	return pending;
}

bool AuthorityState::handback(qint64 nowMs) {
	if (ownerName.isEmpty() || leaderName == ownerName) {
		return false;
	}
	leaderName = ownerName;
	pending.clear();
	epochValue++;
	lastHeartbeat = nowMs;
	state = AuthorityStatus::Running;
	lastReason = QStringLiteral("handback");
	return true;
}

bool AuthorityState::applyChanged(const QString& owner, const QString& leader,
	quint64 epoch, const QString& reason, qint64 nowMs) {
	if (epoch < epochValue) {
		return false;
	}
	if (!owner.isEmpty()) {
		ownerName = owner;
	}
	leaderName = AuthorityIds::peerKey(leader);
	endpointName.clear();
	epochValue = epoch;
	lastHeartbeat = nowMs;
	lastReason = reason;
	state = leaderName.isEmpty() ? AuthorityStatus::NoLeader : AuthorityStatus::Running;
	return true;
}

QJsonObject AuthorityState::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("service"), serviceName);
	object.insert(QStringLiteral("owner"), ownerName);
	object.insert(QStringLiteral("leader"), leaderName);
	object.insert(QStringLiteral("endpoint"), endpointName);
	object.insert(QStringLiteral("epoch"),
		QJsonValue(static_cast<qint64>(epochValue)));
	object.insert(QStringLiteral("revision"),
		QJsonValue(static_cast<qint64>(revisionValue)));
	object.insert(QStringLiteral("status"), authorityStatusName(state));
	object.insert(QStringLiteral("members"),
		QJsonArray::fromStringList(memberList));
	object.insert(QStringLiteral("successors"),
		QJsonArray::fromStringList(successorList));
	object.insert(QStringLiteral("pending"), pending);
	object.insert(QStringLiteral("lastReason"), lastReason);
	return object;
}
