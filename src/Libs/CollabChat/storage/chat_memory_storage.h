#pragma once
#include "Libs/CollabChat/storage/chat_storage.h"

#include <QVector>

/// Хранилище истории в памяти.
///
/// Нужно тестам и предпросмотру: реализует тот же контракт, что и база,
/// поэтому виджет не отличается от рабочего варианта. Сообщения хранятся
/// от старых к новым, `sequence` выдаётся по порядку добавления.
class ChatMemoryStorage final : public IChatStorage {
public:
	explicit ChatMemoryStorage(QString historyId = {});

	QString historyId() const override;
	QVector<CollabChatEntry> load(const CollabChatHistoryRequest& request) override;
	bool append(const QString& text, QString* error = nullptr) override;
	std::optional<int> totalCount() const override;

	/// Добавить готовое сообщение (демо-данные, тесты).
	void addMessage(const QString& author, const QString& text,
		qint64 timestampMs = 0);
	/// Текущее содержимое в порядке от старых к новым.
	QVector<CollabChatEntry> entries() const;

private:
	QString id;
	QVector<CollabChatEntry> items;
	qint64 nextSequence = 1;
};
