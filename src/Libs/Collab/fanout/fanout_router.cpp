#include "Libs/Collab/fanout/fanout_router.h"

#include <QtGlobal>

#include <algorithm>

#include <algorithm>

namespace {

QString canonicalHex(const QString& value) {
	return value.trimmed().toLower();
}

QByteArray dedupeKey(const QByteArray& origin, quint16 channel, quint64 seq, bool down) {
	return origin + '/' + QByteArray::number(channel) + (down ? "d/" : "u/")
		+ QByteArray::number(seq);
}

} // namespace

void FanoutRouter::setParameters(int fanoutWidth, int fanoutThreshold) {
	width = qBound(2, fanoutWidth, 32);
	threshold = qBound(3, fanoutThreshold, 64);
}

int FanoutRouter::fanoutWidth() const {
	return width;
}

int FanoutRouter::fanoutThreshold() const {
	return threshold;
}

quint64 FanoutRouter::recompute(const QString& leaderPeerId, quint64 epoch,
	const QVector<FanoutParticipant>& participants, bool relayTreeEnabled) {
	if (epoch != epochValue) {
		unavailableRelays.clear();
	}
	leaderValue = canonicalHex(leaderPeerId);
	epochValue = epoch;
	topologyRevisionValue++;
	lastParticipants = participants;
	lastRelayTreeEnabled = relayTreeEnabled;

	relayMap.clear();
	directChildList.clear();
	parentMap.clear();
	viewerSet.clear();

	QMap<QString, FanoutParticipant> uniqueViewers;
	for (const auto& participant : participants) {
		const QString id = canonicalHex(participant.peerId);
		if (id.isEmpty() || id == leaderValue || !participant.hasView) {
			continue;
		}
		FanoutParticipant copy = participant;
		copy.peerId = id;
		uniqueViewers.insert(id, copy);
	}
	for (const QString& id : uniqueViewers.keys()) {
		viewerSet.insert(id);
	}
	const QStringList viewers = uniqueViewers.keys();

	auto buildStar = [&]() {
		treeActiveValue = false;
		relayMap.clear();
		directChildList = viewers;
		for (const QString& viewer : viewers) {
			parentMap.insert(viewer, leaderValue);
		}
	};

	if (!relayTreeEnabled || viewers.size() < threshold) {
		buildStar();
		return topologyRevisionValue;
	}

	QVector<FanoutParticipant> candidates;
	for (const auto& participant : viewers) {
		const FanoutParticipant& p = uniqueViewers.value(participant);
		if (p.relayConsent && p.relayCapable && !p.endpoint.isEmpty()
			&& !unavailableRelays.contains(participant)) {
			candidates.append(p);
		}
	}
	std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
		if (a.rttMs != b.rttMs) {
			return a.rttMs < b.rttMs;
		}
		return a.peerId < b.peerId;
	});

	const int desiredRelays = std::min({ static_cast<int>(candidates.size()), width,
		qMax(1, static_cast<int>(viewers.size()) / width) });
	if (desiredRelays <= 0) {
		buildStar();
		return topologyRevisionValue;
	}

	QStringList selectedRelays;
	for (int i = 0; i < desiredRelays; i++) {
		selectedRelays.append(candidates.at(i).peerId);
	}
	selectedRelays.sort();
	QSet<QString> relaySet;
	for (const QString& relay : selectedRelays) {
		relaySet.insert(relay);
	}
	for (const QString& relay : selectedRelays) {
		relayMap.insert(relay, {});
		parentMap.insert(relay, leaderValue);
	}

	QStringList pool;
	for (const QString& viewer : viewers) {
		if (!relaySet.contains(viewer)) {
			pool.append(viewer);
		}
	}
	for (const QString& child : pool) {
		QString bestRelay;
		int bestLoad = width + 1;
		for (const QString& relay : selectedRelays) {
			const int load = relayMap[relay].size();
			if (load < width && (bestRelay.isEmpty() || load < bestLoad
				|| (load == bestLoad && relay < bestRelay))) {
				bestRelay = relay;
				bestLoad = load;
			}
		}
		if (bestRelay.isEmpty()) {
			directChildList.append(child);
			parentMap.insert(child, leaderValue);
		}
		else {
			relayMap[bestRelay].append(child);
			parentMap.insert(child, bestRelay);
		}
	}

	if (directChildList.isEmpty()) {
		bool anyChildren = false;
		for (const auto& list : relayMap) {
			if (!list.isEmpty()) {
				anyChildren = true;
				break;
			}
		}
		if (!anyChildren) {
			buildStar();
			return topologyRevisionValue;
		}
	}
	directChildList.sort();
	for (auto it = relayMap.begin(); it != relayMap.end(); ++it) {
		it.value().sort();
	}
	treeActiveValue = true;
	return topologyRevisionValue;
}

void FanoutRouter::noteRelayUnavailable(const QString& peerId) {
	const QString id = canonicalHex(peerId);
	if (id.isEmpty()) {
		return;
	}
	unavailableRelays.insert(id);
	recompute(leaderValue, epochValue, lastParticipants, lastRelayTreeEnabled);
}

void FanoutRouter::clearUnavailable() {
	unavailableRelays.clear();
}

quint64 FanoutRouter::topologyRevision() const {
	return topologyRevisionValue;
}

quint64 FanoutRouter::epoch() const {
	return epochValue;
}

QString FanoutRouter::leaderPeerId() const {
	return leaderValue;
}

bool FanoutRouter::isTreeActive() const {
	return treeActiveValue;
}

QStringList FanoutRouter::relayIds() const {
	return relayMap.keys();
}

QStringList FanoutRouter::childrenOf(const QString& relayPeerId) const {
	return relayMap.value(canonicalHex(relayPeerId));
}

QStringList FanoutRouter::directChildren() const {
	return directChildList;
}

QStringList FanoutRouter::downlinkPeerIds() const {
	QStringList result = relayIds();
	for (const QString& direct : directChildList) {
		if (!result.contains(direct)) {
			result.append(direct);
		}
	}
	result.sort();
	return result;
}

QString FanoutRouter::parentOf(const QString& peerId) const {
	return parentMap.value(canonicalHex(peerId));
}

bool FanoutRouter::isViewer(const QString& peerId) const {
	return viewerSet.contains(canonicalHex(peerId));
}

QStringList FanoutRouter::allViewers() const {
	QStringList result = viewerSet.values();
	result.sort();
	return result;
}

bool FanoutRouter::applyLocalAssign(quint64 topologyRevision, quint64 epoch,
	const QString& parentPeerId, bool isRelay, const QStringList& children) {
	if (topologyRevision < localRevision) {
		return false;
	}
	localRevision = topologyRevision;
	localEpoch = epoch;
	localActive = true;
	localParentValue = canonicalHex(parentPeerId);
	localRelayValue = isRelay;
	localChildren.clear();
	QSet<QString> uniqueChildren;
	for (const QString& child : children) {
		const QString canonical = canonicalHex(child);
		if (!canonical.isEmpty() && !uniqueChildren.contains(canonical)) {
			uniqueChildren.insert(canonical);
			localChildren.append(canonical);
		}
	}
	localChildren.sort();
	for (auto it = localAttached.begin(); it != localAttached.end();) {
		if (!uniqueChildren.contains(*it)) {
			it = localAttached.erase(it);
		}
		else {
			++it;
		}
	}
	return true;
}

bool FanoutRouter::localTreeActive() const {
	return localActive;
}

quint64 FanoutRouter::localTopologyRevision() const {
	return localRevision;
}

QString FanoutRouter::localParent() const {
	return localParentValue;
}

bool FanoutRouter::localIsRelay() const {
	return localActive && localRelayValue;
}

QStringList FanoutRouter::localAssignedChildren() const {
	return localChildren;
}

bool FanoutRouter::acceptAttach(const QString& childPeerId,
	quint64 topologyRevision, quint64 epoch) {
	if (!localIsRelay() || topologyRevision != localRevision || epoch != localEpoch) {
		return false;
	}
	const QString canonical = canonicalHex(childPeerId);
	if (!localChildren.contains(canonical)) {
		return false;
	}
	localAttached.insert(canonical);
	return true;
}

QStringList FanoutRouter::localAttachedChildren() const {
	QStringList result = localAttached.values();
	result.sort();
	return result;
}

void FanoutRouter::resetLocal() {
	localRevision = 0;
	localEpoch = 0;
	localActive = false;
	localParentValue.clear();
	localRelayValue = false;
	localChildren.clear();
	localAttached.clear();
	clearDedupe();
}

bool FanoutRouter::acceptFrame(const QByteArray& origin, quint16 channel,
	quint64 seq, qint64 nowMs, bool down) {
	if (origin.isEmpty() || seq == 0) {
		return false;
	}
	const QByteArray key = dedupeKey(origin, channel, seq, down);
	const auto existing = dedupeTimes.constFind(key);
	if (existing != dedupeTimes.constEnd()
		&& nowMs - existing.value() < kDedupeTtlMs) {
		return false;
	}
	if (existing == dedupeTimes.constEnd()) {
		if (dedupeRing.size() < kDedupeCapacity) {
			dedupeSlots.insert(key, dedupeRing.size());
			dedupeRing.append(key);
		}
		else {
			const QByteArray evicted = dedupeRing.value(dedupeNextSlot);
			dedupeTimes.remove(evicted);
			dedupeSlots.remove(evicted);
			dedupeRing[dedupeNextSlot] = key;
			dedupeSlots.insert(key, dedupeNextSlot);
			dedupeNextSlot = (dedupeNextSlot + 1) % kDedupeCapacity;
		}
	}
	dedupeTimes.insert(key, nowMs);
	return true;
}

int FanoutRouter::dedupeSize() const {
	return dedupeTimes.size();
}

void FanoutRouter::clearDedupe() {
	dedupeTimes.clear();
	dedupeRing.clear();
	dedupeSlots.clear();
	dedupeNextSlot = 0;
}
