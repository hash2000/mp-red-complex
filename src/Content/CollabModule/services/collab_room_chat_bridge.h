#pragma once

#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Net/net_types.h"

#include <QObject>
#include <QSet>

#include <functional>
#include <memory>

class CollabHostService;
class CollabRoomCore;

struct CollabRoomChatBridgeDeps {
	CollabHostService* host = nullptr;
	CollabRoomCore* core = nullptr;
	/// Отправить управляющий кадр TCP-клиенту (канал control) мимо CollabRoomCore,
	/// например chat-error при недоступности моста до записи в room.db.
	std::function<void(const PeerId& peer, const QByteArray& payload)> sendTcpControl;
	std::function<QString(const PeerId& peer)> subjectForTcpPeer;
	/// Пересинхронизировать набор комнат в CollabRoomCore из CollabHostService.
	std::function<void()> syncRooms;
};

/// Мост между сервером TCP/TLS комнат (CollabRoomCore + room.db) и службой
/// сервисов узла (CollabHostService + ChatJournal + GNS-сеть узла).
///
/// Для локальных сервисов узла обе сети работают в одном пространстве: сообщения
/// телефонов TCP попадают в ChatJournal и GNS-рассылку, а сообщения из чата узла
/// (desktop UI и GNS-пиры) — в room.db и подписчикам TCP с присвоением serverSeq.
/// Для удалённых чатовых сервисов этого узла мост ведёт себя как посредник:
/// входит в сервис на ведущем от имени узла, проверяет права телефонов по политике
/// ведущего (chat-bridge-access-request/response), пересылает сообщения телефонов
/// ведущему с исходным субъектом автора и догружает историю из store ведущего
/// (chat-bridge-history-request/page). Пароль/TLS/E2E каждого транспорта и E2E
/// до ведущего GNS остаются на своих уровнях — мост работает с открытыми JSON
/// внутри процесса узла и не передаёт открытый текст по сети.
class CollabRoomChatBridge final : public QObject {
	Q_OBJECT

public:
	explicit CollabRoomChatBridge(const CollabRoomChatBridgeDeps& deps,
		QObject* parent = nullptr);
	~CollabRoomChatBridge() override;

	void start();
	void stop();
	bool isRunning() const;

	/// Перехват сообщения TCP-клиента до CollabRoomCore. true — мост обработал
	/// или поставил в очередь (CollabRoomCore вызывать не нужно); false — передать
	/// сообщение в CollabRoomCore штатно.
	bool interceptTcpMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload);
	/// Колбэк CollabRoomCore о локальном сообщении пира TCP (после записи и ack).
	void onLocalChat(const PeerId& originPeer, const ChatMessage& message);
	/// Вызывается из периодического таймера CollabRoomHostService для таймаутов.
	void tick();

private:
	struct Private;
	std::unique_ptr<Private> d;
};
