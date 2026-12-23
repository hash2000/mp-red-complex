#include "Libs/CollabChat/storage/chat_memory_storage.h"

#include <QDateTime>
#include <QUuid>

ChatMemoryStorage::ChatMemoryStorage(QString historyId)
	: id(std::move(historyId)) {
}

QString ChatMemoryStorage::historyId() const {
	return id;
}

QVector<CollabChatEntry> ChatMemoryStorage::load(
	const CollabChatHistoryRequest& request) {
	const int limit = qMax(1, request.limit);

	// Хранилище держит сообщения от старых к новым, а загрузка идёт от
	// новых к старым: ищем границу с конца и набираем нужное количество.
	int end = items.size();
	if (request.anchorSequence > 0) {
		end = items.size();
		for (int index = 0; index < items.size(); index++) {
			if (items.at(index).sequence >= request.anchorSequence) {
				end = index;
				break;
			}
		}
	}

	const int start = qMax(0, end - limit);
	QVector<CollabChatEntry> result;
	if (end <= start) {
		return result;
	}
	result.reserve(end - start);
	for (int index = start; index < end; index++) {
		result.append(items.at(index));
	}

	return result;
}

bool ChatMemoryStorage::append(const QString& text, QString* error) {
	if (text.trimmed().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Сообщение пустое.");
		}
		return false;
	}

	addMessage(QStringLiteral("local"), text, QDateTime::currentMSecsSinceEpoch());
	return true;
}

std::optional<int> ChatMemoryStorage::totalCount() const {
	return items.size();
}

void ChatMemoryStorage::addMessage(const QString& author, const QString& text,
	qint64 timestampMs) {
	CollabChatEntry entry;
	entry.message.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	entry.message.author = author;
	entry.message.authorName = author;
	entry.message.text = text;
	entry.message.timestampMs = timestampMs > 0
		? timestampMs : QDateTime::currentMSecsSinceEpoch();
	entry.message.own = author == QStringLiteral("local");
	entry.sequence = nextSequence++;
	items.append(entry);
}

QVector<CollabChatEntry> ChatMemoryStorage::entries() const {
	return items;
}
