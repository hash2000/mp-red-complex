#pragma once
#include "Libs/Diag/log/i_log_sink.h"

#include <QFile>
#include <QMutex>
#include <QString>
#include <QStringList>
#include <QtGlobal>

/// Файловый приёмник с ротацией: текущий файл <base>.log и архивы
/// <base>.1.log ... <base>.<maxFiles-1>.log. Имена файлов-архивов растут
/// с возрастом: .1 — предыдущий, .2 — старше него.
class LogRotatingFileSink final : public ILogSink {
public:
	struct Options {
		QString directory;
		QString baseName = QStringLiteral("redcomplex");
		qint64 maxFileSizeBytes = 8 * 1024 * 1024;
		int maxFiles = 5;
	};

	explicit LogRotatingFileSink(const Options& options);
	~LogRotatingFileSink() override;

	void write(const LogRecord& record) override;
	void flush() override;

	/// Каталог и файлы пригодны для записи: конструктор смог создать каталог.
	bool isValid() const;
	QString errorString() const;

	QString directory() const;
	QString currentFilePath() const;
	/// Существующие файлы журнала: текущий, затем архивы от нового к старому.
	QStringList files() const;

private:
	bool isValidLocked() const;
	bool ensureOpenLocked();
	void rotateLocked();
	QString filePathFor(int index) const;

	mutable QMutex mutex;
	Options options;
	QFile file;
	QString error;
	bool openFailed = false;
};
