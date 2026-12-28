#include "Content/CollabModule/storage/collab_chat_storage.h"
#include "Content/CollabModule/chat/collab_chat_message.h"
#include "Content/CollabModule/services/collab_host_service.h"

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
	result.color = message.color;
	// Своё сообщение подписано ключом текущего пользователя.
	result.own = !ownSubject.isEmpty() && message.author == ownSubject;
	result.attachments = message.attachments;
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

QVector<Feed::Entry> CollabChatStorage::load(const Feed::Request& request) {
	const int limit = qBound(1, qMax(request.limit, 1), kHistoryLimit);
	// Хранилище отдаёт «самые новые в пределах глубины»: по нему модель
	// понимает, что старше уже ничего нет.
	const auto history = fetchHistory(limit);
	if (history.isEmpty()) {
		return {};
	}

	const QString own = host ? host->localSubject() : QString();
	auto insideWindow = [&request](const ChatMessage& message) {
		const qint64 sequence = sequenceFor(message);
		if (request.anchorSequence <= 0) {
			// Якоря нет: `Older` — конец журнала, `Newer` — его начало.
			return request.direction == Feed::Direction::Older;
		}
		return request.direction == Feed::Direction::Older
			? sequence < request.anchorSequence
			: sequence > request.anchorSequence;
	};

	QVector<Feed::Entry> entries;
	entries.reserve(history.size());
	for (const auto& message : history) {
		if (!insideWindow(message)) {
			continue;
		}

		const CollabChatMessage chat = toChatMessage(message, own);
		Feed::Entry entry;
		entry.id = chat.id;
		entry.sequence = sequenceFor(message);
		// Запись несёт сообщение в данных: вид чата соберёт из него карточки
		// по текущей теме, а библиотека ленты останется к чату равнодушной.
		entry.data = QVariant::fromValue(chat);
		entries.append(entry);
	}

	// Журнал пришёл от новых к старым, а модель ждёт от старых к новым.
	std::sort(entries.begin(), entries.end(),
		[](const Feed::Entry& left, const Feed::Entry& right) {
			return left.sequence < right.sequence;
		});

	if (entries.size() > limit) {
		// Отбрасываем то, что дальше от якоря: при загрузке вглубь — самое
		// новое, при загрузке к концу — самое старое.
		entries = request.direction == Feed::Direction::Older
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

bool CollabChatStorage::edit(const QString& messageId, const QString& text,
	QString* error) {
	if (!host) {
		if (error) {
			*error = QStringLiteral("Служба чата недоступна.");
		}
		return false;
	}
	const QString room = serviceId.isEmpty() ? chatId : serviceId;
	return host->editChatMessage(room, messageId, text, error);
}

bool CollabChatStorage::remove(const QString& messageId, QString* error) {
	if (!host) {
		if (error) {
			*error = QStringLiteral("Служба чата недоступна.");
		}
		return false;
	}
	const QString room = serviceId.isEmpty() ? chatId : serviceId;
	return host->deleteChatMessage(room, messageId, error);
}

std::optional<int> CollabChatStorage::totalCount() const {
	// Дешёвого счётчика у журнала нет, а полная история ради числа
	// сообщений не оправдана: глубину ограничивает модель.
	return std::nullopt;
}
