#include "Libs/Base/background_task_registry.h"

namespace {

/// Подпись задачи показывается в одну строку: в статус-баре и в панели задач.
/// Переводы строк и другие пробельные последовательности схлопываются, иначе
/// подпись (например, вставленный в поиск многострочный текст) растягивает
/// статус-бар по вертикали.
QString normalizedLabel(const QString& label) {
	return label.contains(QLatin1Char('\n')) || label.contains(QLatin1Char('\r'))
		|| label.contains(QLatin1Char('\t')) || label.trimmed() != label
		? label.simplified() : label;
}

} // namespace

BackgroundTaskRegistry::BackgroundTaskRegistry(QObject* parent)
	: QObject(parent) {
}

void BackgroundTaskRegistry::beginTask(const QString& id, const QString& label,
	bool pausable, bool cancelable) {
	if (id.isEmpty()) {
		return;
	}

	const bool isNew = !tasks.contains(id);
	TaskInfo info = isNew ? TaskInfo() : tasks.value(id);
	info.label = normalizedLabel(label);
	if (isNew) {
		info.pausable = pausable;
		info.cancelable = cancelable;
		order.append(id);
	}
	tasks.insert(id, info);
	emitTaskChanged();
}

void BackgroundTaskRegistry::updateTask(const QString& id, const QString& label) {
	if (!tasks.contains(id)) {
		beginTask(id, label);
		return;
	}

	const QString normalized = normalizedLabel(label);
	if (tasks.value(id).label != normalized) {
		tasks[id].label = normalized;
		emitTaskChanged();
	}
}

void BackgroundTaskRegistry::setTaskProgress(const QString& id, int progress) {
	auto it = tasks.find(id);
	if (it == tasks.end()) {
		return;
	}

	const int bounded = progress < 0 ? -1 : qBound(0, progress, 100);
	if (it.value().progress == bounded) {
		return;
	}

	it.value().progress = bounded;
	emit taskProgressChanged(id, bounded);
}

void BackgroundTaskRegistry::endTask(const QString& id) {
	if (tasks.remove(id) > 0) {
		order.removeAll(id);
		emitTaskChanged();
	}
}

void BackgroundTaskRegistry::setTaskPaused(const QString& id, bool paused) {
	auto it = tasks.find(id);
	if (it == tasks.end() || !it.value().pausable || it.value().paused == paused) {
		return;
	}

	it.value().paused = paused;
	emit taskPausedChanged(id, paused);
	emitTaskChanged();
}

void BackgroundTaskRegistry::requestCancel(const QString& id) {
	auto it = tasks.find(id);
	if (it == tasks.end() || !it.value().cancelable || it.value().cancelling) {
		return;
	}

	it.value().cancelling = true;
	emit taskCancelRequested(id);
	emitTaskChanged();
}

bool BackgroundTaskRegistry::isPaused(const QString& id) const {
	return tasks.value(id).paused;
}

bool BackgroundTaskRegistry::isCancelRequested(const QString& id) const {
	return tasks.value(id).cancelling;
}

bool BackgroundTaskRegistry::hasTask(const QString& id) const {
	return tasks.contains(id);
}

int BackgroundTaskRegistry::taskCount() const {
	return tasks.size();
}

QStringList BackgroundTaskRegistry::labels() const {
	QStringList result;
	result.reserve(order.size());
	for (const QString& id : order) {
		if (tasks.contains(id)) {
			result.append(tasks.value(id).label);
		}
	}
	return result;
}

QStringList BackgroundTaskRegistry::taskIds() const {
	QStringList result;
	result.reserve(order.size());
	for (const QString& id : order) {
		if (tasks.contains(id)) {
			result.append(id);
		}
	}
	return result;
}

BackgroundTaskRegistry::TaskInfo BackgroundTaskRegistry::task(const QString& id) const {
	return tasks.value(id);
}

void BackgroundTaskRegistry::emitTaskChanged() {
	emit tasksChanged();
}
