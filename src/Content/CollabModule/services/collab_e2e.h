#pragma once
#include "Libs/Identity/identity.h"

#include <QByteArray>
#include <QHash>
#include <QPointer>

#include <memory>
#include <optional>

class UsersService;

/// Криптопримитивы прикладного E2E-слоя Collab.
///
/// Слой не зависит от GNS/relay: сообщение запечатывается ключом отправителя
/// для X25519-ключа получателя. Релей видит только шифротекст.
class ICollabCrypto {
public:
	virtual ~ICollabCrypto() = default;

	virtual QByteArray seal(const QByteArray& recipientBoxPublicKey,
		const QByteArray& plaintext) const = 0;
	virtual std::optional<QByteArray> open(const QByteArray& senderBoxPublicKey,
		const QByteArray& sealed) const = 0;
};

/// Кодек на явных ключах: production-путь и тесты.
class IdentityCollabCrypto final : public ICollabCrypto {
public:
	explicit IdentityCollabCrypto(IdentityKeys keys);
	~IdentityCollabCrypto() override;

	QByteArray seal(const QByteArray& recipientBoxPublicKey,
		const QByteArray& plaintext) const override;
	std::optional<QByteArray> open(const QByteArray& senderBoxPublicKey,
		const QByteArray& sealed) const override;

private:
	IdentityKeys keys;
};

/// Production-кодек поверх UsersService: ключи не покидают его pimpl.
class UsersCollabCrypto final : public ICollabCrypto {
public:
	explicit UsersCollabCrypto(UsersService* users);

	QByteArray seal(const QByteArray& recipientBoxPublicKey,
		const QByteArray& plaintext) const override;
	std::optional<QByteArray> open(const QByteArray& senderBoxPublicKey,
		const QByteArray& sealed) const override;

private:
	QPointer<UsersService> users;
};

namespace CollabE2E {

/// Конверт: [version 1][seq 8 big-endian][payload].
QByteArray encode(quint64 seq, const QByteArray& payload);
std::optional<QByteArray> decode(const QByteArray& plaintext,
	quint64* seq = nullptr);

/// Групповой ключ комнаты и AEAD-конверт.
QByteArray generateRoomKey();
QByteArray sealGroup(const QByteArray& roomKey, quint64 epoch, quint16 channel,
	quint64 seq, const QByteArray& payload);
std::optional<QByteArray> openGroup(const QByteArray& roomKey,
	const QByteArray& sealed, quint64* epoch = nullptr,
	quint16* channel = nullptr, quint64* seq = nullptr);

/// Защита от повторов входящих сообщений по (peer, channel, seq).
class ReplayGuard {
public:
	bool accept(const QByteArray& peerId, quint16 channel, quint64 seq);
	void reset(const QByteArray& peerId);
	void clear();

private:
	QHash<QByteArray, QHash<quint16, quint64>> lastSeq;
};

} // namespace CollabE2E
