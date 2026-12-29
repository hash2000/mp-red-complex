#include "Libs/Feed/model/feed_model.h"

#include "Libs/Feed/storage/feed_storage.h"

#include <QHash>
#include <QString>
#include <QVector>

namespace Feed {

class Model::Private {
public:
	Model* q = nullptr;
	std::unique_ptr<IFeedStorage> storage;
	Options options;
	QVector<Entry> entries;
	QHash<QString, int> indexById;
	bool loading = false;
	bool exhausted = false;

	void reindex();
	bool contains(const QString& id) const;
	qint64 oldestSequence() const;
	qint64 newestSequence() const;
};

void Model::Private::reindex() {
	indexById.clear();
	for (int index = 0; index < entries.size(); index++) {
		indexById.insert(entries.at(index).id, index);
	}
}

bool Model::Private::contains(const QString& id) const {
	return indexById.contains(id);
}

qint64 Model::Private::oldestSequence() const {
	return entries.isEmpty() ? 0 : entries.first().sequence;
}

qint64 Model::Private::newestSequence() const {
	return entries.isEmpty() ? 0 : entries.last().sequence;
}

Model::Model(QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
}

Model::~Model() = default;

void Model::setStorage(std::unique_ptr<IFeedStorage> storage) {
	d->storage = std::move(storage);
	d->entries.clear();
	d->indexById.clear();
	d->exhausted = false;
}

IFeedStorage* Model::storage() const {
	return d->storage.get();
}

void Model::setOptions(const Options& options) {
	d->options = options;
	if (d->options.maxDepth <= 0) {
		d->options.maxDepth = 1000;
	}
	if (d->options.pageSize <= 0) {
		d->options.pageSize = 100;
	}
	trimToDepth();
}

const Options& Model::options() const {
	return d->options;
}

void Model::reload() {
	d->entries.clear();
	d->indexById.clear();
	d->exhausted = false;

	if (!d->storage) {
		emit reset();
		return;
	}

	// Первая страница — самые новые записи: лента чата открывается на конце
	// разговора, а глубина подгружается прокруткой.
	Request request;
	request.anchorSequence = 0;
	request.limit = qMin(d->options.pageSize, d->options.maxDepth);
	request.direction = Direction::Older;
	const auto page = d->storage->load(request);

	// Граница глубины: лишние старые записи отбрасываются ещё до показа.
	const int excess = page.size() - d->options.maxDepth;
	d->entries = excess > 0 ? page.mid(excess) : page;
	d->reindex();
	d->exhausted = page.size() < request.limit;

	emit reset();
	emit loadingChanged(false);
}

bool Model::loadOlder() {
	if (!d->storage || d->loading || d->exhausted) {
		return false;
	}
	if (d->entries.size() >= d->options.maxDepth) {
		// Глубина исчерпана: подгружать больше некуда, даже если в журнале
		// записи ещё есть.
		d->exhausted = true;
		return false;
	}

	const int room = d->options.maxDepth - d->entries.size();
	Request request;
	// Якорь — самый старый загруженный номер.
	request.anchorSequence = d->oldestSequence();
	request.limit = qMin(d->options.pageSize, room);
	request.direction = Direction::Older;
	if (request.limit <= 0) {
		d->exhausted = true;
		return false;
	}

	const qint64 previousNewest = d->newestSequence();
	d->loading = true;
	emit loadingChanged(true);

	const auto page = d->storage->load(request);
	d->loading = false;

	// Граница могла вернуть уже показанную запись или ничего нового для этой
	// глубины: отбрасываем повторы, иначе лента получит дубликаты.
	QVector<Entry> fresh;
	fresh.reserve(page.size());
	bool reachedNewer = false;
	for (const auto& entry : page) {
		if (entry.sequence >= previousNewest && previousNewest > 0) {
			reachedNewer = true;
			break;
		}
		if (!d->contains(entry.id)) {
			fresh.append(entry);
		}
	}

	if (fresh.isEmpty()) {
		d->exhausted = true;
		emit loadingChanged(false);
		return false;
	}

	d->entries = fresh + d->entries;
	d->reindex();
	// История кончилась, только если хранилище вернуло меньше, чем
	// запрошено, и запрос шёл полной страницей (иначе урезал предел глубины).
	d->exhausted = reachedNewer
		|| (page.size() < request.limit && request.limit == d->options.pageSize);
	trimToDepth();

	emit olderLoaded(fresh.size());
	emit loadingChanged(false);
	return true;
}

void Model::loadAll() {
	while (loadOlder()) {
	}
}

const QVector<Entry>& Model::entries() const {
	return d->entries;
}

int Model::count() const {
	return d->entries.size();
}

bool Model::isEmpty() const {
	return d->entries.isEmpty();
}

bool Model::contains(const QString& id) const {
	return d->contains(id);
}

bool Model::hasOlder() const {
	return !d->exhausted && d->entries.size() < d->options.maxDepth;
}

bool Model::isLoading() const {
	return d->loading;
}

bool Model::append(const Entry& entry) {
	if (entry.id.isEmpty() || d->contains(entry.id)) {
		return false;
	}

	Entry stored = entry;
	if (!d->entries.isEmpty()) {
		// Порядок строго возрастающий: даже если хранилище прислало запись с
		// меньшим номером, она встаёт в конец.
		stored.sequence = qMax(d->newestSequence() + 1,
			d->entries.last().sequence + 1);
	}
	else {
		// Первая запись продолжает журнал: для порядка хватает монотонности.
		stored.sequence = qMax<qint64>(1, entry.sequence);
	}

	d->entries.append(stored);
	d->indexById.insert(stored.id, d->entries.size() - 1);
	trimToDepth();
	emit appended(stored);
	return true;
}

bool Model::update(const Entry& entry) {
	const auto it = d->indexById.constFind(entry.id);
	if (entry.id.isEmpty() || it == d->indexById.constEnd()) {
		return false;
	}
	Entry stored = entry;
	stored.sequence = d->entries.at(it.value()).sequence;
	d->entries[it.value()] = stored;
	emit updated(stored.id);
	return true;
}

bool Model::remove(const QString& id) {
	const auto it = d->indexById.constFind(id);
	if (it == d->indexById.constEnd()) {
		return false;
	}
	d->entries.removeAt(it.value());
	d->reindex();
	emit removed(id);
	return true;
}

void Model::trimToDepth() {
	const int limit = d->options.maxDepth;
	if (limit <= 0 || d->entries.size() <= limit) {
		return;
	}

	const int removed = d->entries.size() - limit;
	d->entries.remove(0, removed);
	d->reindex();
	emit trimmed(removed);
}

} // namespace Feed
