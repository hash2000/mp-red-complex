#include "Content/CollabModule/storage/collab_chat_storage.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/Collab/chat/chat_message.h"

#include <QDebug>

#include <algorithm>

namespace {

/// Ключ границы истории.
///
/// Журнал отдаёт сообщения без своей нумерации, а модели нужен устойчивый
/// порядок. Время сообщения и есть граница: оно монотонно по журналу и
/// сохраняется между запусками, в отличие от индекса в списке.
qint64 sequenceFor(const ChatMessage& message) {
	return message.timestampMs;
}

CollabChatMessage toChatMessage(const ChatMessage& message,
	const QString& ownSubject) {
	CollabChatMessage result;
	result.id = message.id;
	result.author = message.author;
	result.authorName = message.authorName;
	result.text = message.text;
	result.timestampMs = message.timestampMs;
	// Своё сообщение подписано ключом текущего пользователя.
	result.own = !ownSubject.isEmpty() && message.author == ownSubject;
	return result;
}

} // namespace

CollabChatStorage::CollabChatStorage(CollabHostService* host,
	const QString& serviceId, const QString& chatId)
	: host(host)
	, serviceId(serviceId)
	, chatId(chatId) {
}

QString CollabChatStorage::historyId() const {
	return serviceId.isEmpty() ? chatId : serviceId;
}

QVector<ChatMessage> CollabChatStorage::fetchHistory(int limit) const {
	if (!host) {
		return {};
	}

	// Журнал отдаёт историю от новых к старым.
	return serviceId.isEmpty() ? host->localChatHistory(chatId, limit)
		: host->chatHistory(serviceId, limit);
}

QVector<CollabChatEntry> CollabChatStorage::load(
	const CollabChatHistoryRequest& request) {
	const int limit = qBound(1, qMax(request.limit, 1), kHistoryLimit);
	// Хранилище отдаёт «самые новые в пределах глубины»: по нему модель
	// понимает, что старше уже ничего нет.
	const auto history = fetchHistory(limit);
	if (history.isEmpty()) {
		return {};
	}

	const QString own = host ? host->localSubject() : QString();
	auto messageOlderThan = [&request](const ChatMessage& message) {
		const qint64 sequence = sequenceFor(message);
		if (request.anchorSequence <= 0) {
			// Якоря нет: `Older` — конец журнала, `Newer` — его начало.
			return request.direction == CollabChatDirection::Older;
		}
		return request.direction == CollabChatDirection::Older
			? sequence < request.anchorSequence
			: sequence > request.anchorSequence;
	};

	QVector<CollabChatEntry> entries;
	entries.reserve(history.size());
	for (const auto& message : history) {
		if (!messageOlderThan(message)) {
			continue;
		}
		CollabChatEntry entry;
		entry.message = toChatMessage(message, own);
		entry.sequence = sequenceFor(message);
		entries.append(entry);
	}

	// Журнал пришёл от новых к старым, а список показывает снизу вверх.
	std::sort(entries.begin(), entries.end(),
		[](const CollabChatEntry& left, const CollabChatEntry& right) {
			return left.sequence < right.sequence;
		});

	if (entries.size() > limit) {
		// Отбрасываем то, что дальше от якоря: при загрузке вглубь — самое
		// новое, при загрузке к концу — самое старое.
		entries = request.direction == CollabChatDirection::Older
			? entries.mid(0, limit)
			: entries.mid(entries.size() - limit);
	}
	return entries;
}

bool CollabChatStorage::append(const QString& text, QString* error) {
	if (!host) {
		if (error) {
			*error = QStringLiteral("Служба чата недоступна.");
		}
		return false;
	}

	const bool sent = serviceId.isEmpty()
		? host->appendLocalChat(chatId, text, error)
		: host->sendChat(serviceId, text, error);
	if (!sent) {
		qWarning() << "CollabChatStorage: append failed:"
			<< (error ? *error : QString());
	}
	return sent;
}

std::optional<int> CollabChatStorage::totalCount() const {
	// Дешёвого счётчика у журнала нет, а полная история ради числа
	// сообщений не оправдана: глубину ограничивает модель.
	return std::nullopt;
}
