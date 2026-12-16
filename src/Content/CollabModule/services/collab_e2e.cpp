#include "Content/CollabModule/services/collab_e2e.h"
#include "Content/UsersModule/services/users_service.h"

#include <QtEndian>

#include <utility>

namespace {

constexpr quint8 kVersion = 1;
constexpr int kHeaderSize = 9;

} // namespace

IdentityCollabCrypto::IdentityCollabCrypto(IdentityKeys keys)
	: keys(std::move(keys)) {
}

IdentityCollabCrypto::~IdentityCollabCrypto() {
	keys.wipe();
}

QByteArray IdentityCollabCrypto::seal(const QByteArray& recipientBoxPublicKey,
	const QByteArray& plaintext) const {
	return Identity::seal(keys, recipientBoxPublicKey, plaintext);
}

std::optional<QByteArray> IdentityCollabCrypto::open(
	const QByteArray& senderBoxPublicKey, const QByteArray& sealed) const {
	return Identity::open(keys, senderBoxPublicKey, sealed);
}

UsersCollabCrypto::UsersCollabCrypto(UsersService* users)
	: users(users) {
}

QByteArray UsersCollabCrypto::seal(const QByteArray& recipientBoxPublicKey,
	const QByteArray& plaintext) const {
	return users ? users->sealMessage(recipientBoxPublicKey, plaintext)
		: QByteArray();
}

std::optional<QByteArray> UsersCollabCrypto::open(
	const QByteArray& senderBoxPublicKey, const QByteArray& sealed) const {
	return users ? users->openMessage(senderBoxPublicKey, sealed) : std::nullopt;
}

QByteArray CollabE2E::encode(quint64 seq, const QByteArray& payload) {
	QByteArray plaintext;
	plaintext.reserve(kHeaderSize + payload.size());
	plaintext.append(static_cast<char>(kVersion));

	char sequence[8] = {};
	qToBigEndian(seq, sequence);
	plaintext.append(sequence, sizeof(sequence));
	plaintext.append(payload);
	return plaintext;
}

std::optional<QByteArray> CollabE2E::decode(const QByteArray& plaintext,
	quint64* seq) {
	if (plaintext.size() < kHeaderSize
		|| static_cast<quint8>(plaintext.at(0)) != kVersion) {
		return std::nullopt;
	}
	if (seq) {
		*seq = qFromBigEndian<quint64>(
			reinterpret_cast<const uchar*>(plaintext.constData() + 1));
	}
	return plaintext.mid(kHeaderSize);
}

bool CollabE2E::ReplayGuard::accept(const QByteArray& peerId, quint16 channel,
	quint64 seq) {
	if (seq == 0) {
		return false;
	}
	auto& channels = lastSeq[peerId];
	const auto previous = channels.constFind(channel);
	if (previous != channels.constEnd() && seq <= previous.value()) {
		return false;
	}
	channels.insert(channel, seq);
	return true;
}

void CollabE2E::ReplayGuard::reset(const QByteArray& peerId) {
	lastSeq.remove(peerId);
}

void CollabE2E::ReplayGuard::clear() {
	lastSeq.clear();
}
