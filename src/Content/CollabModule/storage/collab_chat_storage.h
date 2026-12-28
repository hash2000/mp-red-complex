#pragma once
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Feed/feed/feed_types.h"
#include "Libs/Feed/storage/feed_storage.h"

#include <QString>
#include <QVector>

#include <optional>

class CollabHostService;

/// Хранилище истории чата поверх журнала коллаборации.
///
/// Библиотека ленты умеет показывать записи, но не знает, откуда они берутся.
/// Здесь история связана с сетевым слоем: текст уходит в журнал сервиса
/// (`sendChat`) или в личный чат (`appendLocalChat`), а читается из журнала,
/// который держит историю в базе `collab_chat`.
///
/// Запись ленты несёт сообщение целиком в своих данных: вид чата разбирает его
/// в карточки по текущей теме, поэтому хранилище не зависит от оформления.
class CollabChatStorage final : public Feed::IFeedStorage {
public:
	/// Предел, до которого журнал отдаёт историю за один запрос.
	static constexpr int kHistoryLimit = 1000;

	/// `serviceId` — сервис комнаты; пусто — личный чат с идентификатором
	/// `chatId`.
	CollabChatStorage(CollabHostService* host, const QString& serviceId,
		const QString& chatId);

	QString historyId() const override;
	QVector<Feed::Entry> load(const Feed::Request& request) override;
	std::optional<int> totalCount() const override;

	/// Отправить сообщение в журнал. Возвращает false и текст ошибки, если
	/// транспорт недоступен или отказал.
	bool append(const QString& text, QString* error = nullptr);
	bool edit(const QString& messageId, const QString& text,
		QString* error = nullptr);
	bool remove(const QString& messageId, QString* error = nullptr);

private:
	QVector<ChatMessage> fetchHistory(int limit) const;

	CollabChatStorage(const CollabChatStorage&) = delete;
	CollabChatStorage& operator=(const CollabChatStorage&) = delete;

	CollabHostService* host = nullptr;
	QString serviceId;
	QString chatId;
};
