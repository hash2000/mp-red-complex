#include "Content/DirectoryExplorerModule/services/directory_operation.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Libs/Base/background_task_registry.h"

#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <QUuid>

namespace {

/// Текст ошибки сервиса о существующем элементе (см. DirectoryExplorerService).
bool isConflict(const QString& error) {
	return error.contains(QStringLiteral("уже существует"), Qt::CaseInsensitive);
}

/// Удалить файл или каталог: сначала в корзину, если она доступна.
bool removeToTrash(const QString& path, QString& error) {
	if (!QFileInfo::exists(path)) {
		error = QStringLiteral("Элемент не найден: %1").arg(path);
		return false;
	}

	if (!QFile::moveToTrash(path)) {
		error = QStringLiteral("Не удалось переместить в корзину: %1").arg(path);
		return false;
	}

	return true;
}

} // namespace

DirectoryOperation::DirectoryOperation(DirectoryExplorerService* service,
	BackgroundTaskRegistry* tasks, QObject* parent)
	: QObject(parent)
	, _service(service)
	, _tasks(tasks) {
}

DirectoryOperation::~DirectoryOperation() = default;

QString DirectoryOperation::kindLabel(Kind kind) {
	switch (kind) {
	case Kind::Copy:
		return QStringLiteral("копирование");
	case Kind::Move:
		return QStringLiteral("перемещение");
	case Kind::Remove:
		return QStringLiteral("удаление");
	}

	return QString();
}

QString DirectoryOperation::start(Kind kind, const QList<DirectoryAddress>& sources,
	const DirectoryAddress& target, bool overwrite, const ConflictHandler& onConflict,
	bool permanentDelete) {
	if (!_service || sources.isEmpty() || _running) {
		return QString();
	}

	if (kind != Kind::Remove && !target.isValid()) {
		return QString();
	}

	_kind = kind;
	_sources = sources;
	_target = target;
	_overwrite = overwrite;
	_onConflict = onConflict;
	_permanent = permanentDelete;
	_next = 0;
	_completed = 0;
	_error.clear();
	_running = true;
	_cancelled = false;

	// Одна задача на операцию: id уникален, чтобы параллельные операции не
	// перетирали подпись и прогресс друг друга.
	_taskId = QStringLiteral("explorer.%1.%2").arg(kindLabel(kind),
		QUuid::createUuid().toString(QUuid::WithoutBraces));
	if (_tasks) {
		_tasks->beginTask(_taskId,
			tr("%1: %2 элементов").arg(kindLabel(kind)).arg(sources.size()),
			true, true);
		_tasks->setTaskProgress(_taskId, 0);
	}

	scheduleNext();
	return _taskId;
}

bool DirectoryOperation::isRunning() const {
	return _running;
}

QString DirectoryOperation::taskId() const {
	return _taskId;
}

int DirectoryOperation::total() const {
	return _sources.size();
}

int DirectoryOperation::completed() const {
	return _completed;
}

void DirectoryOperation::scheduleNext() {
	// Следующий элемент — в следующем обороте цикла событий: успевают
	// обработаться нажатия кнопок панели задач.
	QTimer::singleShot(0, this, [this] { runNext(); });
}

void DirectoryOperation::runNext() {
	if (!_running) {
		return;
	}

	if (_tasks && _tasks->isCancelRequested(_taskId)) {
		_cancelled = true;
		finish(true, true, QString());
		return;
	}

	if (_tasks && _tasks->isPaused(_taskId)) {
		QTimer::singleShot(50, this, [this] { runNext(); });
		return;
	}

	if (_next >= _sources.size()) {
		finish(true, false, _error);
		return;
	}

	const auto source = _sources.at(_next);
	QString error;
	bool done = applyOne(source, error);
	if (!done && isConflict(error) && _onConflict && !_overwrite) {
		// Пользователь решает, перезаписать ли элемент.
		if (_onConflict(source)) {
			_overwrite = true;
			done = applyOne(source, error);
		}
		else {
			_cancelled = true;
			finish(true, true, QString());
			return;
		}
	}

	if (!done) {
		// Ошибка останавливает операцию: молча пропускать элементы нельзя,
		// иначе пользователь не узнает, что часть файлов не обработана.
		finish(false, false, error);
		return;
	}

	_next++;
	_completed++;
	if (_tasks) {
		_tasks->setTaskProgress(_taskId,
			_sources.isEmpty() ? 100 : (_completed * 100) / _sources.size());
		_tasks->updateTask(_taskId, tr("%1: %2 из %3")
			.arg(kindLabel(_kind)).arg(_completed).arg(_sources.size()));
	}
	emit progressed(_completed, _sources.size());
	scheduleNext();
}

bool DirectoryOperation::applyOne(const DirectoryAddress& source, QString& error) {
	switch (_kind) {
	case Kind::Copy:
		return _service->copy(source, _target, _overwrite, error);
	case Kind::Move:
		return _service->move(source, _target, _overwrite, error);
	case Kind::Remove:
		if (_permanent || (source.scheme() != DirectoryAddress::Scheme::File
			&& source.scheme() != DirectoryAddress::Scheme::Lan)) {
			return _service->remove(source, error);
		}
		return removeToTrash(source.nativePath(), error);
	}

	return false;
}

void DirectoryOperation::finish(bool ok, bool cancelled, const QString& error) {
	_running = false;
	if (_tasks && !_taskId.isEmpty()) {
		_tasks->endTask(_taskId);
	}

	emit finished(ok, cancelled, _completed, error);
}
