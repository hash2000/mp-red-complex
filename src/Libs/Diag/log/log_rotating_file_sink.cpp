#include "Libs/Diag/log/log_rotating_file_sink.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>

#include <algorithm>

namespace {

constexpr qint64 kMinFileSizeBytes = 64 * 1024;

} // namespace

LogRotatingFileSink::LogRotatingFileSink(const Options& options)
	: options(options) {
	this->options.maxFileSizeBytes = std::max(this->options.maxFileSizeBytes, kMinFileSizeBytes);
	this->options.maxFiles = std::max(this->options.maxFiles, 1);

	if (this->options.baseName.trimmed().isEmpty()) {
		this->options.baseName = QStringLiteral("redcomplex");
	}

	if (this->options.directory.trimmed().isEmpty()) {
		error = QStringLiteral("Каталог журнала не задан.");
		return;
	}

	this->options.directory = QDir(this->options.directory).absolutePath();
	if (!QDir().mkpath(this->options.directory)) {
		error = QStringLiteral("Не удалось создать каталог журнала: %1")
			.arg(this->options.directory);
	}
}

LogRotatingFileSink::~LogRotatingFileSink() {
	QMutexLocker locker(&mutex);
	if (file.isOpen()) {
		file.flush();
		file.close();
	}
}

void LogRotatingFileSink::write(const LogRecord& record) {
	QMutexLocker locker(&mutex);
	if (!isValidLocked() || !ensureOpenLocked()) {
		return;
	}

	QByteArray line = logRecordToJsonLine(record);
	line.append('\n');

	if (file.write(line) != line.size()) {
		error = QStringLiteral("Не удалось записать журнал в %1").arg(file.fileName());
		file.close();
		return;
	}

	// Сброс после каждой записи: хвост журнала должен пережить падение процесса.
	file.flush();

	if (file.size() >= options.maxFileSizeBytes) {
		rotateLocked();
	}
}

void LogRotatingFileSink::flush() {
	QMutexLocker locker(&mutex);
	if (file.isOpen()) {
		file.flush();
	}
}

bool LogRotatingFileSink::isValid() const {
	QMutexLocker locker(&mutex);
	return isValidLocked();
}

QString LogRotatingFileSink::errorString() const {
	QMutexLocker locker(&mutex);
	return error;
}

QString LogRotatingFileSink::directory() const {
	QMutexLocker locker(&mutex);
	return options.directory;
}

QString LogRotatingFileSink::currentFilePath() const {
	QMutexLocker locker(&mutex);
	return filePathFor(0);
}

QStringList LogRotatingFileSink::files() const {
	QMutexLocker locker(&mutex);

	QStringList result;
	for (int index = 0; index < options.maxFiles; index++) {
		const auto path = filePathFor(index);
		if (QFileInfo::exists(path)) {
			result.append(path);
		}
	}
	return result;
}

bool LogRotatingFileSink::isValidLocked() const {
	return error.isEmpty();
}

bool LogRotatingFileSink::ensureOpenLocked() {
	if (file.isOpen()) {
		return true;
	}

	if (openFailed) {
		return false;
	}

	file.setFileName(filePathFor(0));
	if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
		error = QStringLiteral("Не удалось открыть журнал %1: %2")
			.arg(file.fileName(), file.errorString());
		openFailed = true;
		return false;
	}

	return true;
}

void LogRotatingFileSink::rotateLocked() {
	file.close();

	if (options.maxFiles <= 1) {
		QFile::remove(filePathFor(0));
		return;
	}

	QFile::remove(filePathFor(options.maxFiles - 1));

	for (int index = options.maxFiles - 2; index >= 0; index--) {
		const auto from = filePathFor(index);
		if (!QFile::exists(from)) {
			continue;
		}

		const auto to = filePathFor(index + 1);
		QFile::remove(to);
		if (!QFile::rename(from, to)) {
			error = QStringLiteral("Не удалось повернуть журнал %1 -> %2").arg(from, to);
			return;
		}
	}
}

QString LogRotatingFileSink::filePathFor(int index) const {
	const auto name = index <= 0
		? QStringLiteral("%1.log").arg(options.baseName)
		: QStringLiteral("%1.%2.log").arg(options.baseName).arg(index);

	return QDir(options.directory).absoluteFilePath(name);
}
