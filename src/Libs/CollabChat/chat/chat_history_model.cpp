#include "Libs/CollabChat/chat/chat_history_model.h"
#include "Libs/CollabChat/storage/chat_storage.h"

#include <QDateTime>
#include <QHash>

class ChatHistoryModel::Private {
public:
	ChatHistoryModel* q = nullptr;
	std::unique_ptr<IChatStorage> storage;
	CollabChatHistoryOptions options;
	QVector<CollabChatEntry> entries;
	QHash<QString, int> indexById;
	bool loading = false;
	bool exhausted = false;

	void reindex();
	bool contains(const QString& id) const;
	qint64 oldestSequence() const;
	qint64 newestSequence() const;
};

void ChatHistoryModel::Private::reindex() {
	indexById.clear();
	for (int index = 0; index < entries.size(); index++) {
		indexById.insert(entries.at(index).message.id, index);
	}
}

bool ChatHistoryModel::Private::contains(const QString& id) const {
	return indexById.contains(id);
}

qint64 ChatHistoryModel::Private::oldestSequence() const {
	return entries.isEmpty() ? 0 : entries.first().sequence;
}

qint64 ChatHistoryModel::Private::newestSequence() const {
	return entries.isEmpty() ? 0 : entries.last().sequence;
}

ChatHistoryModel::ChatHistoryModel(QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
}

ChatHistoryModel::~ChatHistoryModel() = default;

void ChatHistoryModel::setStorage(std::unique_ptr<IChatStorage> storage) {
	d->storage = std::move(storage);
	d->entries.clear();
	d->indexById.clear();
	d->exhausted = false;
}

IChatStorage* ChatHistoryModel::storage() const {
	return d->storage.get();
}

void ChatHistoryModel::setOptions(const CollabChatHistoryOptions& options) {
	d->options = options;
	if (d->options.maxDepth <= 0) {
		d->options.maxDepth = 1000;
	}
	if (d->options.pageSize <= 0) {
		d->options.pageSize = 100;
	}
	trimToDepth();
}

const CollabChatHistoryOptions& ChatHistoryModel::options() const {
	return d->options;
}

void ChatHistoryModel::reload() {
	d->entries.clear();
	d->indexById.clear();
	d->exhausted = false;

	if (!d->storage) {
		emit reset();
		return;
	}

	// Первая страница — самые новые сообщения: чат открывается на конце
	// разговора, а глубина подгружается прокруткой.
	CollabChatHistoryRequest request;
	request.anchorSequence = 0;
	request.limit = qMin(d->options.pageSize, d->options.maxDepth);
	request.direction = CollabChatDirection::Older;
	const auto page = d->storage->load(request);

	// Граница глубины: лишние старые сообщения отбрасываются ещё до показа.
	// Первая страница ограничена тем же пределом, поэтому сигнал здесь не
	// нужен: представление ещё пустое и всё равно пересобирается.
	const int excess = page.size() - d->options.maxDepth;
	d->entries = excess > 0 ? page.mid(excess) : page;
	d->reindex();
	d->exhausted = page.size() < request.limit;

	emit reset();
	emit loadingChanged(false);
}

bool ChatHistoryModel::loadOlder() {
	if (!d->storage || d->loading || d->exhausted) {
		return false;
	}
	if (d->entries.size() >= d->options.maxDepth) {
		// Глубина исчерпана: подгружать больше некуда, даже если в журнале
		// сообщения ещё есть.
		d->exhausted = true;
		return false;
	}

	const int room = d->options.maxDepth - d->entries.size();
	CollabChatHistoryRequest request;
	// Якорь — самое старое загруженное порядковое значение.
	request.anchorSequence = d->oldestSequence();
	request.limit = qMin(d->options.pageSize, room);
	request.direction = CollabChatDirection::Older;
	if (request.limit <= 0) {
		d->exhausted = true;
		return false;
	}

	const auto previousNewest = d->newestSequence();
	d->loading = true;
	emit loadingChanged(true);

	const auto page = d->storage->load(request);
	d->loading = false;

	// Граница могла вернуть уже показанное сообщение или ничего нового для
	// этой глубины: отбрасываем повторы, иначе список получит дубликаты.
	QVector<CollabChatEntry> fresh;
	fresh.reserve(page.size());
	bool reachedNewer = false;
	for (const auto& entry : page) {
		if (entry.sequence >= previousNewest && previousNewest > 0) {
			reachedNewer = true;
			break;
		}
		if (!d->contains(entry.message.id)) {
			fresh.append(entry);
		}
	}

	if (fresh.isEmpty()) {
		d->exhausted = true;
		emit loadingChanged(false);
		return false;
	}

	// Ограничение глубины: не даём загруженной истории обогнать предел и
	// сообщаем представлению, сколько сообщений снято сверху.
	d->entries = fresh + d->entries;
	d->reindex();
	// Журнал кончился только если хранилище вернуло меньше, чем запрошено, 
	// и запрос шёл полной страницей (иначе урезал сам предел глубины).
	d->exhausted = reachedNewer
		|| (page.size() < request.limit && request.limit == d->options.pageSize);
	trimToDepth();

	emit olderLoaded(fresh.size());
	emit loadingChanged(false);
	return true;
}

void ChatHistoryModel::loadAll() {
	while (loadOlder()) {
	}
}

const QVector<CollabChatEntry>& ChatHistoryModel::entries() const {
	return d->entries;
}

int ChatHistoryModel::count() const {
	return d->entries.size();
}

bool ChatHistoryModel::isEmpty() const {
	return d->entries.isEmpty();
}

bool ChatHistoryModel::containsMessage(const QString& id) const {
	return d->contains(id);
}

bool ChatHistoryModel::hasOlder() const {
	return !d->exhausted && d->entries.size() < d->options.maxDepth;
}

bool ChatHistoryModel::isLoading() const {
	return d->loading;
}

bool ChatHistoryModel::appendMessage(const CollabChatMessage& message) {
	if (message.id.isEmpty() || d->contains(message.id)) {
		return false;
	}

	CollabChatEntry entry;
	entry.message = message;
	if (!d->entries.isEmpty()) {
		// Порядок — строго возрастающий: даже если хранилище прислало
		// сообщение с меньшим номером, оно встаёт в конец.
		entry.sequence = qMax(d->newestSequence() + 1,
			d->entries.last().sequence + 1);
	}
	else {
		// Последовательность первого сообщения продолжает журнал: у
		// хранилища она своя, но для порядка в модели достаточно монотонности.
		entry.sequence = 1;
	}

	d->entries.append(entry);
	d->indexById.insert(entry.message.id, d->entries.size() - 1);
	trimToDepth();
	emit messageAppended(entry);
	return true;
}

bool ChatHistoryModel::sendMessage(const QString& text, QString* error) {
	if (!d->storage) {
		if (error) {
			*error = QStringLiteral("История чата недоступна.");
		}
		return false;
	}

	const QString body = text.trimmed();
	if (body.isEmpty()) {
		return false;
	}

	const QString previousId = d->entries.isEmpty()
		? QString()
		: d->entries.last().message.id;
	if (!d->storage->append(body, error)) {
		return false;
	}

	// Старое хранилище возвращает сообщение сигналом, а не записью. Если
	// после отправки в модели его так и не появилось, синтезируем запись:
	// иначе отправка на локальной базе осталась бы невидимой до перезагрузки.
	const bool arrived = !d->entries.isEmpty()
		&& (d->entries.last().message.id != previousId
			|| d->entries.last().message.text == body);
	if (arrived) {
		return true;
	}

	const qint64 sequence = d->newestSequence() + 1;
	CollabChatEntry entry;
	entry.sequence = sequence;
	entry.message.id = QStringLiteral("local-%1").arg(sequence);
	entry.message.text = body;
	entry.message.timestampMs = QDateTime::currentMSecsSinceEpoch();
	entry.message.own = true;
	appendMessage(entry.message);
	return true;
}

void ChatHistoryModel::trimToDepth() {
	const int limit = d->options.maxDepth;
	if (limit <= 0 || d->entries.size() <= limit) {
		return;
	}

	const int removed = d->entries.size() - limit;
	d->entries.remove(0, removed);
	d->reindex();
	emit messagesTrimmed(removed);
}
