#include "Content/DirectoryExplorerModule/services/directory_search_operation.h"

#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Libs/Base/background_task_registry.h"

#include <QTimer>

#include <memory>

struct DirectorySearchOperation::Private {
	DirectoryExplorerService* service = nullptr;
	BackgroundTaskRegistry* registry = nullptr;
	QString taskId;
	DirectorySearchQuery query;
	DirectoryAddress root;
	QList<DirectoryAddress> pending;
	QSet<QString> visited;
	DirectoryEntryList results;
	std::unique_ptr<DirectorySearchMatcher> matcher;
	bool running = false;
	bool cancelled = false;
	int scanned = 0;
};

namespace {

/// Сколько каталогов обработать за один шаг: одно перечисление каталога —
/// один шаг, чтобы большие выборки не блокировали интерфейс.
constexpr int kNotificationsPerStep = 1;

} // namespace

DirectorySearchOperation::DirectorySearchOperation(DirectoryExplorerService* service,
	BackgroundTaskRegistry* registry, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->service = service;
	d->registry = registry;
}

DirectorySearchOperation::~DirectorySearchOperation() {
	if (d->running) {
		cancel();
	}
}

bool DirectorySearchOperation::isRunning() const {
	return d->running;
}

QString DirectorySearchOperation::taskId() const {
	return d->taskId;
}

void DirectorySearchOperation::start(const DirectoryAddress& root,
	const DirectorySearchQuery& query) {
	cancel();

	if (!d->service) {
		emit finished({}, true, tr("Сервис проводника недоступен"));
		return;
	}

	d->query = query;
	d->root = root;
	d->matcher = std::make_unique<DirectorySearchMatcher>(query);
	if (!d->matcher->isValid()) {
		const QString error = d->matcher->error();
		d->matcher.reset();
		emit finished({}, true, error);
		return;
	}

	d->pending.clear();
	d->visited.clear();
	d->results.clear();
	d->scanned = 0;
	d->cancelled = false;
	d->running = true;

	d->taskId = QStringLiteral("explorer.search");
	if (d->registry) {
		d->registry->beginTask(d->taskId, tr("Поиск: %1").arg(query.text), true, true);
		d->registry->setTaskProgress(d->taskId, -1);
	}

	d->pending.append(root);
	schedule();
}

void DirectorySearchOperation::cancel() {
	if (!d->running) {
		return;
	}

	d->cancelled = true;
	if (d->registry) {
		d->registry->endTask(d->taskId);
	}
	d->running = false;
	d->pending.clear();
}

void DirectorySearchOperation::schedule() {
	QTimer::singleShot(0, this, &DirectorySearchOperation::step);
}

void DirectorySearchOperation::updateLabel() {
	if (!d->registry || d->taskId.isEmpty()) {
		return;
	}

	d->registry->updateTask(d->taskId, tr("Поиск: %1 (найдено %2)")
		.arg(d->query.text).arg(d->results.size()));
}

void DirectorySearchOperation::step() {
	if (!d->running || d->cancelled) {
		return;
	}

	// Отмена и пауза приходят от реестра задач.
	if (d->registry) {
		if (d->registry->isCancelRequested(d->taskId)) {
			finish({}, true, {});
			return;
		}
		if (d->registry->isPaused(d->taskId)) {
			schedule();
			return;
		}
	}

	if (d->pending.isEmpty()) {
		updateLabel();
		finish(d->results, false, {});
		return;
	}

	for (int index = 0; index < kNotificationsPerStep && !d->pending.isEmpty(); index++) {
		const DirectoryAddress directory = d->pending.takeFirst();
		const QString key = directory.toString();
		if (d->visited.contains(key)) {
			continue;
		}
		d->visited.insert(key);

		QString error;
		const auto entries = d->service->list(directory, error);
		if (!error.isEmpty()) {
			continue;
		}

		for (const auto& entry : entries) {
			if (d->results.size() >= d->query.maxResults) {
				updateLabel();
				finish(d->results, false, {});
				return;
			}

			if (!d->query.includeHidden && entry.isHidden) {
				continue;
			}

			d->scanned++;

			// Фильтры типа: файлы и каталоги ищутся независимо. Каталог
			// проверяется только по имени (его содержимое не читается), но
			// обход заходит в него при рекурсивном поиске всегда.
			const bool typeAllowed = entry.isDirectory
				? d->query.byDirectories : d->query.byFiles;
			bool matches = false;
			if (typeAllowed) {
				matches = d->query.byName && d->matcher->matchesName(entry.name);
				if (!matches && d->query.byContents && !entry.isDirectory) {
					QString readError;
					const auto data = d->service->readFile(entry.address, readError);
					if (readError.isEmpty() && data.size() <= d->query.maxContentBytes) {
						matches = d->matcher->matchesContent(data);
					}
				}
			}

			if (matches) {
				d->results.append(entry);
			}

			// Совпавший каталог не только попадает в результаты, но и
			// раскрывается дальше при рекурсивном поиске.
			if (entry.isDirectory && d->query.recursive) {
				d->pending.append(entry.address);
			}
		}
	}

	updateLabel();
	schedule();
}

void DirectorySearchOperation::finish(const DirectoryEntryList& entries,
	bool cancelled, const QString& error) {
	if (d->registry) {
		if (d->registry->hasTask(d->taskId)) {
			d->registry->endTask(d->taskId);
		}
	}
	d->running = false;
	d->pending.clear();
	emit finished(entries, cancelled, error);
}
