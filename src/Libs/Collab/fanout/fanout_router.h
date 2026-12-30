#pragma once

#include <QByteArray>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

struct FanoutParticipant {
	QString peerId;
	QString endpoint;
	bool hasView = true;
	bool relayConsent = false;
	bool relayCapable = false;
	qint64 rttMs = 0;
};

class FanoutRouter {
public:
	static constexpr int kDedupeCapacity = 4096;
	static constexpr qint64 kDedupeTtlMs = 30000;

	void setParameters(int width, int threshold);
	int fanoutWidth() const;
	int fanoutThreshold() const;

	quint64 recompute(const QString& leaderPeerId, quint64 epoch,
		const QVector<FanoutParticipant>& participants, bool relayTreeEnabled);
	void noteRelayUnavailable(const QString& peerId);
	void clearUnavailable();
	quint64 topologyRevision() const;
	quint64 epoch() const;
	QString leaderPeerId() const;
	bool isTreeActive() const;
	QStringList relayIds() const;
	QStringList childrenOf(const QString& relayPeerId) const;
	QStringList directChildren() const;
	QStringList downlinkPeerIds() const;
	QString parentOf(const QString& peerId) const;
	bool isViewer(const QString& peerId) const;
	QStringList allViewers() const;

	bool applyLocalAssign(quint64 topologyRevision, quint64 epoch,
		const QString& parentPeerId, bool isRelay, const QStringList& children);
	bool localTreeActive() const;
	quint64 localTopologyRevision() const;
	QString localParent() const;
	bool localIsRelay() const;
	QStringList localAssignedChildren() const;
	bool acceptAttach(const QString& childPeerId, quint64 topologyRevision,
		quint64 epoch);
	QStringList localAttachedChildren() const;
	void resetLocal();

	bool acceptFrame(const QByteArray& origin, quint16 channel, quint64 seq,
		qint64 nowMs, bool down = false);
	int dedupeSize() const;
	void clearDedupe();

private:
	int width = 8;
	int threshold = 16;
	quint64 topologyRevisionValue = 0;
	quint64 epochValue = 0;
	QString leaderValue;
	bool treeActiveValue = false;
	QMap<QString, QVector<QString>> relayMap;
	QStringList directChildList;
	QHash<QString, QString> parentMap;
	QSet<QString> viewerSet;
	QVector<FanoutParticipant> lastParticipants;
	bool lastRelayTreeEnabled = false;
	QSet<QString> unavailableRelays;

	quint64 localRevision = 0;
	quint64 localEpoch = 0;
	bool localActive = false;
	QString localParentValue;
	bool localRelayValue = false;
	QStringList localChildren;
	QSet<QString> localAttached;

	QHash<QByteArray, qint64> dedupeTimes;
	QVector<QByteArray> dedupeRing;
	QHash<QByteArray, int> dedupeSlots;
	int dedupeNextSlot = 0;
};
