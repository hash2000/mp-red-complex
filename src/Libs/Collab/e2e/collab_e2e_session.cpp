#include "Libs/Collab/e2e/collab_e2e_session.h"

#include <QDataStream>
#include <QIODevice>

namespace {

constexpr int kBoxPublicKeyBytes = 32;

} // namespace

struct CollabE2ESession::Private {
	struct PeerSecurity {
		QByteArray boxPublicKey;
		bool e2e = false;
	};

	std::shared_ptr<ICollabCrypto> crypto;
	SendRawCallback sendRaw;

	QHash<PeerId, PeerSecurity> security;
	QHash<PeerId, QHash<ChannelId, quint64>> outgoingSeq;
	CollabE2E::ReplayGuard incomingSeq;
	bool groupAuthority = false;
	bool groupReady = false;
	QByteArray roomKey;
	quint64 roomEpoch = 0;
	quint64 groupSeq = 0;
	QHash<PeerId, bool> peerGroupReady;
	CollabE2E::ReplayGuard groupReplay;
	CollabE2E::ReplayGuard innerGroupReplay;

	bool sendPairwise(const PeerId& peer, ChannelId channel,
		const QByteArray& payload, QString* error) {
		const auto peerSecurity = security.constFind(peer);
		if (!sendRaw || peerSecurity == security.constEnd() || !peerSecurity->e2e) {
			if (error) {
				*error = QStringLiteral("E2E-сессия с пиром не установлена.");
			}
			return false;
		}
		auto& channelSeq = outgoingSeq[peer];
		const quint64 seq = channelSeq.value(channel, 0) + 1;
		const QByteArray sealed = crypto->seal(peerSecurity->boxPublicKey,
			CollabE2E::encode(seq, payload));
		if (sealed.isEmpty()) {
			if (error) {
				*error = QStringLiteral("Не удалось запечатать E2E-сообщение.");
			}
			return false;
		}
		channelSeq.insert(channel, seq);
		return sendRaw(peer, channel, sealed, error);
	}

	void rotateRoomKey() {
		if (!groupAuthority || !crypto) {
			return;
		}
		roomKey = CollabE2E::generateRoomKey();
		roomEpoch++;
		groupSeq = 0;
		groupReady = true;
		peerGroupReady.clear();
		groupReplay.clear();
		innerGroupReplay.clear();
		const auto peers = security.keys();
		for (const auto& peer : peers) {
			QByteArray offer;
			offer.append(char(1));
			QDataStream stream(&offer, QIODevice::Append);
			stream.setByteOrder(QDataStream::BigEndian);
			stream << roomEpoch;
			offer.append(roomKey);
			sendPairwise(peer, 0, offer, nullptr);
		}
	}

	void sendKeyAck(const PeerId& peer) {
		QByteArray ack;
		ack.append(char(2));
		QDataStream stream(&ack, QIODevice::Append);
		stream.setByteOrder(QDataStream::BigEndian);
		stream << roomEpoch;
		sendPairwise(peer, 0, ack, nullptr);
	}
};

CollabE2ESession::CollabE2ESession(std::shared_ptr<ICollabCrypto> crypto,
	SendRawCallback sendRaw)
	: d(std::make_unique<Private>()) {
	d->crypto = std::move(crypto);
	d->sendRaw = std::move(sendRaw);
}

CollabE2ESession::~CollabE2ESession() = default;

bool CollabE2ESession::isE2EEnabled() const {
	return d->crypto != nullptr;
}

bool CollabE2ESession::addPeer(const PeerSessionInfo& session) {
	Private::PeerSecurity security;
	security.boxPublicKey = session.identity.boxPublicKey;
	security.e2e = d->crypto
		&& session.features.contains(QStringLiteral("collab.e2e.v1"))
		&& security.boxPublicKey.size() == kBoxPublicKeyBytes;
	if (d->crypto && !security.e2e) {
		return false;
	}
	d->security.insert(session.id, security);
	d->outgoingSeq.remove(session.id);
	d->incomingSeq.reset(session.id);
	if (d->groupAuthority) {
		d->rotateRoomKey();
	}
	return true;
}

void CollabE2ESession::removePeer(const PeerId& peer) {
	d->security.remove(peer);
	d->outgoingSeq.remove(peer);
	d->incomingSeq.reset(peer);
	d->peerGroupReady.remove(peer);
	if (d->groupAuthority && !d->security.isEmpty()) {
		d->rotateRoomKey();
	}
}

void CollabE2ESession::setGroupAuthority(bool enabled) {
	if (enabled == d->groupAuthority) {
		return;
	}
	d->groupAuthority = enabled;
	if (!enabled) {
		d->groupReady = false;
		d->peerGroupReady.clear();
		d->roomKey.clear();
		d->roomEpoch = 0;
		d->groupSeq = 0;
		d->groupReplay.clear();
		d->innerGroupReplay.clear();
		return;
	}
	if (d->crypto && d->sendRaw && !d->security.isEmpty()) {
		d->rotateRoomKey();
	}
}

bool CollabE2ESession::isGroupKeyAuthority() const {
	return d->groupAuthority;
}

quint64 CollabE2ESession::groupEpoch() const {
	return d->roomEpoch;
}

bool CollabE2ESession::hasGroupRoomKey() const {
	return d->groupReady && d->roomKey.size() == 32;
}

bool CollabE2ESession::send(const PeerId& peer, ChannelId channel,
	const QByteArray& payload, QString* error) {
	if (error) {
		error->clear();
	}
	if (!d->sendRaw) {
		if (error) {
			*error = QStringLiteral("Сетевой транспорт не запущен.");
		}
		return false;
	}
	if (d->crypto) {
		const auto security = d->security.constFind(peer);
		if (security == d->security.constEnd() || !security->e2e) {
			if (error) {
				*error = QStringLiteral("E2E-сессия с пиром не установлена.");
			}
			return false;
		}
		if (d->groupReady && d->peerGroupReady.value(peer, false)) {
			const quint64 seq = ++d->groupSeq;
			const QByteArray wire = CollabE2E::sealGroup(d->roomKey, d->roomEpoch,
				channel, seq, payload);
			if (wire.isEmpty()) {
				if (error) {
					*error = QStringLiteral("Не удалось запечатать групповое E2E-сообщение.");
				}
				return false;
			}
			return d->sendRaw(peer, channel, wire, error);
		}
		return d->sendPairwise(peer, channel, payload, error);
	}
	return d->sendRaw(peer, channel, payload, error);
}

bool CollabE2ESession::sendPairwise(const PeerId& peer, ChannelId channel,
	const QByteArray& payload, QString* error) {
	return d->sendPairwise(peer, channel, payload, error);
}

QByteArray CollabE2ESession::sealGroupForOrigin(ChannelId channel,
	const QByteArray& originPeerId, const QByteArray& payload) {
	const QByteArray origin = normalizePeerId(originPeerId);
	if (!hasGroupRoomKey() || origin.isEmpty()) {
		return {};
	}
	const quint64 seq = ++d->groupSeq;
	return CollabE2E::sealGroup(d->roomKey, d->roomEpoch, channel, seq,
		payload, origin);
}

std::optional<QByteArray> CollabE2ESession::openRelayedGroup(ChannelId channel,
	const QByteArray& originPeerId, const QByteArray& sealed) {
	const QByteArray origin = normalizePeerId(originPeerId);
	if (!hasGroupRoomKey() || origin.isEmpty()) {
		return std::nullopt;
	}
	quint64 epoch = 0;
	quint16 groupChannel = 0;
	quint64 seq = 0;
	const auto body = CollabE2E::openGroup(d->roomKey, sealed, &epoch,
		&groupChannel, &seq, origin);
	if (!body || epoch != d->roomEpoch || groupChannel != channel) {
		return std::nullopt;
	}
	if (!d->innerGroupReplay.accept(origin, channel, seq)) {
		return std::nullopt;
	}
	return body;
}

std::optional<QByteArray> CollabE2ESession::decryptIncoming(const PeerId& peer,
	ChannelId channel, const QByteArray& payload) {
	if (d->groupReady && payload.startsWith(QByteArrayLiteral("CGRP"))) {
		quint64 epoch = 0;
		quint16 groupChannel = 0;
		quint64 seq = 0;
		const auto body = CollabE2E::openGroup(d->roomKey, payload, &epoch,
			&groupChannel, &seq);
		if (!body || epoch != d->roomEpoch || groupChannel != channel) {
			return std::nullopt;
		}
		if (!d->groupReplay.accept(peer, channel, seq)) {
			return std::nullopt;
		}
		return body;
	}
	const auto security = d->security.constFind(peer);
	if (security != d->security.constEnd() && security->e2e) {
		if (!d->crypto) {
			return std::nullopt;
		}
		const auto plaintext = d->crypto->open(security->boxPublicKey, payload);
		if (!plaintext) {
			return std::nullopt;
		}
		quint64 seq = 0;
		const auto body = CollabE2E::decode(*plaintext, &seq);
		if (!body || !d->incomingSeq.accept(peer, channel, seq)) {
			return std::nullopt;
		}
		if (!d->groupAuthority && !body->isEmpty()
			&& static_cast<quint8>(body->at(0)) == 1
			&& body->size() >= 1 + 8 + 32) {
			QDataStream stream(*body);
			stream.setByteOrder(QDataStream::BigEndian);
			char type = 0;
			quint64 epoch = 0;
			stream >> type;
			stream >> epoch;
			if (type == 1) {
				const QByteArray key = body->mid(9, 32);
				if (key.size() == 32) {
					d->roomKey = key;
					d->roomEpoch = epoch;
					d->groupReady = true;
					d->peerGroupReady[peer] = true;
					d->groupReplay.reset(peer);
					d->innerGroupReplay.clear();
					d->sendKeyAck(peer);
					return std::nullopt;
				}
			}
		}
		if (!body->isEmpty() && static_cast<quint8>(body->at(0)) == 2
			&& body->size() >= 9) {
			QDataStream stream(*body);
			stream.setByteOrder(QDataStream::BigEndian);
			char type = 0;
			quint64 epoch = 0;
			stream >> type >> epoch;
			if (type == 2 && epoch == d->roomEpoch) {
				d->peerGroupReady[peer] = true;
				return std::nullopt;
			}
		}
		return body;
	}
	return payload;
}
