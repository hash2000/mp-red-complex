#pragma once
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/CollabChat/storage/chat_storage.h"

#include <QString>
#include <QVector>

#include <optional>

class CollabHostService;

/// Хранилище истории чата поверх журнала коллаборации.
///
/// Библиотека `Libs/CollabChat` умеет показывать историю, но не знает, откуда
/// она берётся. Здесь история связана с сетевым слоем: текст уходит в журнал
/// сервиса (`sendChat`) или в личный чат (`appendLocalChat`), а читается из
/// журнала, который уже сам держит историю в базе `collab_chat`.
class CollabChatStorage final : public IChatStorage {
public:
	/// Предел, до которого журнал отдаёт историю за один запрос.
	static constexpr int kHistoryLimit = 1000;

	/// `serviceId` — сервис комнаты; пусто — личный чат с идентификатором
	/// `chatId`.
	CollabChatStorage(CollabHostService* host, const QString& serviceId,
		const QString& chatId);

	QString historyId() const override;
	QVector<CollabChatEntry> load(
		const CollabChatHistoryRequest& request) override;
	bool append(const QString& text, QString* error = nullptr) override;
	std::optional<int> totalCount() const override;

private:
	QVector<ChatMessage> fetchHistory(int limit) const;

	CollabChatStorage(const CollabChatStorage&) = delete;
	CollabChatStorage& operator=(const CollabChatStorage&) = delete;

	CollabHostService* host = nullptr;
	QString serviceId;
	QString chatId;
};
