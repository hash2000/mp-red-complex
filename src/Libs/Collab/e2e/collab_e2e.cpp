#include "Libs/Collab/e2e/collab_e2e.h"

#include <QtEndian>

#include <sodium.h>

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

namespace {

constexpr quint8 kGroupVersion = 3;
constexpr char kWireGroup[] = "CGRP";
constexpr int kGroupHeaderBytes = 1 + 8 + 2 + 8;

void appendUInt64(QByteArray& data, quint64 value) {
	for (int shift = 56; shift >= 0; shift -= 8) {
		data.append(static_cast<char>((value >> shift) & 0xff));
	}
}

quint64 readUInt64(const QByteArray& data, int offset) {
	quint64 value = 0;
	for (int i = 0; i < 8; i++) {
		value = (value << 8) | static_cast<quint8>(data.at(offset + i));
	}
	return value;
}

} // namespace

QByteArray CollabE2E::generateRoomKey() {
	QByteArray key(crypto_secretbox_KEYBYTES, Qt::Uninitialized);
	randombytes_buf(key.data(), static_cast<size_t>(key.size()));
	return key;
}

QByteArray CollabE2E::sealGroup(const QByteArray& roomKey, quint64 epoch,
	quint16 channel, quint64 seq, const QByteArray& payload,
	const QByteArray& extraAad) {
	if (roomKey.size() != crypto_secretbox_KEYBYTES || extraAad.size() > 65535) {
		return {};
	}
	QByteArray plaintext;
	plaintext.reserve(kGroupHeaderBytes + (extraAad.isEmpty() ? 0 : 6 + extraAad.size())
		+ payload.size());
	plaintext.append(static_cast<char>(kGroupVersion));
	appendUInt64(plaintext, epoch);
	plaintext.append(static_cast<char>((channel >> 8) & 0xff));
	plaintext.append(static_cast<char>(channel & 0xff));
	appendUInt64(plaintext, seq);
	if (!extraAad.isEmpty()) {
		plaintext.append("AAD1", 4);
		plaintext.append(static_cast<char>((extraAad.size() >> 8) & 0xff));
		plaintext.append(static_cast<char>(extraAad.size() & 0xff));
		plaintext.append(extraAad);
	}
	plaintext.append(payload);

	QByteArray nonce(crypto_secretbox_NONCEBYTES, Qt::Uninitialized);
	randombytes_buf(nonce.data(), static_cast<size_t>(nonce.size()));
	QByteArray ciphertext(plaintext.size() + crypto_secretbox_MACBYTES,
		Qt::Uninitialized);
	crypto_secretbox_easy(
		reinterpret_cast<unsigned char*>(ciphertext.data()),
		reinterpret_cast<const unsigned char*>(plaintext.constData()),
		static_cast<unsigned long long>(plaintext.size()),
		reinterpret_cast<const unsigned char*>(nonce.constData()),
		reinterpret_cast<const unsigned char*>(roomKey.constData()));
	QByteArray wire;
	wire.reserve(4 + nonce.size() + ciphertext.size());
	wire.append(kWireGroup);
	wire.append(nonce);
	wire.append(ciphertext);
	return wire;
}

std::optional<QByteArray> CollabE2E::openGroup(const QByteArray& roomKey,
	const QByteArray& sealed, quint64* epoch, quint16* channel, quint64* seq,
	const QByteArray& extraAad) {
	if (roomKey.size() != crypto_secretbox_KEYBYTES
		|| sealed.size() < 4 + crypto_secretbox_NONCEBYTES
			+ crypto_secretbox_MACBYTES
		|| !sealed.startsWith(QByteArray(kWireGroup))) {
		return std::nullopt;
	}
	const QByteArray nonce = sealed.mid(4, crypto_secretbox_NONCEBYTES);
	const QByteArray ciphertext = sealed.mid(4 + crypto_secretbox_NONCEBYTES);
	QByteArray plaintext(ciphertext.size() - crypto_secretbox_MACBYTES,
		Qt::Uninitialized);
	if (crypto_secretbox_open_easy(
		reinterpret_cast<unsigned char*>(plaintext.data()),
		reinterpret_cast<const unsigned char*>(ciphertext.constData()),
		static_cast<unsigned long long>(ciphertext.size()),
		reinterpret_cast<const unsigned char*>(nonce.constData()),
		reinterpret_cast<const unsigned char*>(roomKey.constData())) != 0) {
		return std::nullopt;
	}
	if (plaintext.size() < kGroupHeaderBytes
		|| static_cast<quint8>(plaintext.at(0)) != kGroupVersion) {
		return std::nullopt;
	}
	int bodyOffset = kGroupHeaderBytes;
	if (extraAad.isEmpty() && plaintext.size() >= kGroupHeaderBytes + 6
		&& memcmp(plaintext.constData() + kGroupHeaderBytes, "AAD1", 4) == 0) {
		const int aadLen = ((static_cast<quint8>(plaintext.at(kGroupHeaderBytes + 4)) << 8)
			| static_cast<quint8>(plaintext.at(kGroupHeaderBytes + 5)));
		if (kGroupHeaderBytes + 6 + aadLen <= plaintext.size()) {
			return std::nullopt;
		}
	}
	if (!extraAad.isEmpty()) {
		if (plaintext.size() < kGroupHeaderBytes + 6
			|| memcmp(plaintext.constData() + kGroupHeaderBytes, "AAD1", 4) != 0) {
			return std::nullopt;
		}
		const int aadLen = ((static_cast<quint8>(plaintext.at(kGroupHeaderBytes + 4)) << 8)
			| static_cast<quint8>(plaintext.at(kGroupHeaderBytes + 5)));
		if (aadLen != extraAad.size()
			|| plaintext.size() < kGroupHeaderBytes + 6 + aadLen
			|| plaintext.mid(kGroupHeaderBytes + 6, aadLen) != extraAad) {
			return std::nullopt;
		}
		bodyOffset += 6 + aadLen;
	}
	if (epoch) {
		*epoch = readUInt64(plaintext, 1);
	}
	if (channel) {
		*channel = static_cast<quint16>(
			(static_cast<quint8>(plaintext.at(9)) << 8)
			| static_cast<quint8>(plaintext.at(10)));
	}
	if (seq) {
		*seq = readUInt64(plaintext, 11);
	}
	return plaintext.mid(bodyOffset);
}
