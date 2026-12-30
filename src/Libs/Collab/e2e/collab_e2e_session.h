#pragma once

#include "Libs/Collab/e2e/collab_e2e.h"
#include "Libs/Net/net_types.h"

#include <functional>
#include <memory>
#include <optional>

/// Транспортно-независимая E2E-сессия (парные и групповые ключи, replay-guard).
///
/// Отправка исходных байтов в транспорт выполняется через колбэк `sendRaw`
/// без повторного шифрования: вызывающий передаёт `IPeerChannel::send` или
/// прямой канал своего транспорта. QtCore-only, общий для GUI и CollabRoom.
class CollabE2ESession {
public:
	using SendRawCallback = std::function<bool(const PeerId& peer,
		ChannelId channel, const QByteArray& bytes, QString* error)>;

	CollabE2ESession(std::shared_ptr<ICollabCrypto> crypto,
		SendRawCallback sendRaw);
	~CollabE2ESession();

	bool isE2EEnabled() const;
	bool addPeer(const PeerSessionInfo& session);
	void removePeer(const PeerId& peer);

	void setGroupAuthority(bool enabled);
	bool isGroupKeyAuthority() const;
	quint64 groupEpoch() const;
	bool hasGroupRoomKey() const;

	bool send(const PeerId& peer, ChannelId channel, const QByteArray& payload,
		QString* error = nullptr);
	bool sendPairwise(const PeerId& peer, ChannelId channel,
		const QByteArray& payload, QString* error = nullptr);
	QByteArray sealGroupForOrigin(ChannelId channel,
		const QByteArray& originPeerId, const QByteArray& payload);
	std::optional<QByteArray> openRelayedGroup(ChannelId channel,
		const QByteArray& originPeerId, const QByteArray& sealed);

	/// Возвращает plaintext для приложения либо std::nullopt, если кадр
	/// отклонён или является служебным конвертом обмена ключами.
	std::optional<QByteArray> decryptIncoming(const PeerId& peer,
		ChannelId channel, const QByteArray& payload);

private:
	struct Private;
	std::unique_ptr<Private> d;
};
