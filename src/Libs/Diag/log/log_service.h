#pragma once
#include "Libs/Diag/breadcrumbs/breadcrumbs.h"
#include "Libs/Diag/log/log_level.h"
#include "Libs/Diag/log/log_record.h"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <memory>

/// Параметры запуска журнала.
struct LogServiceOptions {
	LogLevel minimumLevel = LogLevel::Info;
	int ringCapacity = 4096;
	bool redact = true;
};

/// Параметры файлового приёмника.
struct LogFileOptions {
	QString directory;
	QString baseName = QStringLiteral("redcomplex");
	qint64 maxFileSizeBytes = 8 * 1024 * 1024;
	int maxFiles = 5;
};

/// Журнал приложения: перехватывает сообщения Qt (qDebug/qInfo/qWarning/
/// qCritical/qFatal), обезличивает их, складывает в кольцевой буфер в памяти
/// и, если включён, в файл с ротацией.
///
/// Обработчик сообщений Qt глобальный, поэтому одновременно может работать
/// только один запущенный экземпляр; повторный start() вернёт false.
class LogService final : public QObject {
	Q_OBJECT

public:
	explicit LogService(QObject* parent = nullptr);
	~LogService() override;

	/// Устанавливает обработчик сообщений Qt. Сообщения, пришедшие до
	/// запуска, не перехватываются.
	bool start(const LogServiceOptions& options = {});
	/// Снимает обработчик и возвращает прежний; накопленные записи остаются.
	void stop();
	bool isRunning() const;

	/// Подключает файловый приёмник. Требует запущенного журнала.
	bool enableFileLogging(const LogFileOptions& options);
	void disableFileLogging();
	bool isFileLogging() const;
	QString logDirectory() const;
	QStringList logFiles() const;

	void setMinimumLevel(LogLevel level);
	LogLevel minimumLevel() const;

	void setRedactionEnabled(bool enabled);
	bool isRedactionEnabled() const;

	/// Последние записи в порядке поступления.
	QVector<LogRecord> recentRecords() const;
	/// Ёмкость кольцевого буфера записей.
	int recentCapacity() const;
	/// Последние записи в виде JSON-строк (не более maxRecords, 0 — все).
	QStringList recentLines(int maxRecords = 0) const;

	void flush();

	Breadcrumbs& breadcrumbs();
	const Breadcrumbs& breadcrumbs() const;
	void addBreadcrumb(const QString& category, const QString& message,
		const QVariantMap& data = {});
	/// Дублирует breadcrumbs в файл, чтобы события пережили падение.
	void enableBreadcrumbJournal(const QString& path);
	QString breadcrumbJournalPath() const;

	QDateTime startedAt() const;
	/// Причина последней ошибки: запуск занят другим экземпляром, каталог
	/// журнала недоступен и т.п.
	QString lastError() const;

	/// Запущенный экземпляр журнала. Обработчик сообщений Qt глобальный,
	/// поэтому активный журнал в процессе один; nullptr — журнал не запущен.
	static LogService* active();

	/// Вызывается установленным обработчиком сообщений Qt. Публичный,
	/// потому что обработчик — свободная функция без доступа к приватным
	/// членам; вручную вызывать не нужно.
	void writeQtMessage(QtMsgType type, const QMessageLogContext& context,
		const QString& message);

signals:
	/// Запись добавлена. Сигнал приходит в потоке, где возникло сообщение;
	/// подписчик в другом потоке получит его через соединение в очередь.
	void recordWritten(const LogRecord& record);

private:
	class Private;
	std::unique_ptr<Private> d;
};
