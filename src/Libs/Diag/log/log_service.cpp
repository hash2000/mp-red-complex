#include "Libs/Diag/log/log_service.h"
#include "Libs/Diag/log/log_redactor.h"
#include "Libs/Diag/log/log_ring_buffer_sink.h"
#include "Libs/Diag/log/log_rotating_file_sink.h"
#include "Libs/Diag/metrics/metric_types.h"
#include "Libs/Diag/metrics/metrics_service.h"

#include <QDateTime>
#include <QStringList>

#include <array>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <mutex>

namespace {

std::atomic<LogService*> gActiveService{ nullptr };
thread_local bool gInsideHandler = false;

void diagMessageHandler(QtMsgType type, const QMessageLogContext& context,
	const QString& message) {
	// Сообщение, напечатанное изнутри обработчика (например, приёмником),
	// повторно не перехватываем — иначе возможна бесконечная рекурсия.
	if (gInsideHandler) {
		return;
	}

	gInsideHandler = true;
	if (auto* service = gActiveService.load(std::memory_order_acquire)) {
		service->writeQtMessage(type, context, message);
	}
	gInsideHandler = false;
}

} // namespace

class LogService::Private {
public:
	LogService* q = nullptr;

	LogServiceOptions options;
	LogRedactor redactor;
	Breadcrumbs breadcrumbs;

	std::unique_ptr<LogRingBufferSink> ring;
	std::shared_ptr<LogRotatingFileSink> fileSink;

	mutable std::mutex sinkMutex;
	QtMessageHandler previousHandler = nullptr;

	std::atomic<int> minimumLevel{ static_cast<int>(LogLevel::Info) };
	std::atomic<qint64> sequence{ 0 };

	bool running = false;
	QDateTime startedAt;
	QString lastError;

	/// Счётчики метрик привязываются к реестру при первой записи: журнал
	/// может стартовать раньше сервиса метрик.
	mutable std::mutex metricsMutex;
	std::atomic<bool> metricsBound{ false };
	MetricCounter recordsCounter;
	std::array<MetricCounter, 5> levelCounters{};
	MetricCounter breadcrumbsCounter;

	void bindMetrics();

	/// Копия указателя под замком: запись в файл выполняется уже без него.
	std::shared_ptr<LogRotatingFileSink> takeFileSink() const {
		std::lock_guard<std::mutex> lock(sinkMutex);
		return fileSink;
	}
};

void LogService::Private::bindMetrics() {
	if (metricsBound.load(std::memory_order_acquire)) {
		return;
	}

	std::lock_guard<std::mutex> lock(metricsMutex);
	if (metricsBound.load(std::memory_order_relaxed)) {
		return;
	}

	auto* metrics = MetricsService::active();
	if (!metrics) {
		return;
	}

	recordsCounter = metrics->counter(QStringLiteral("redcomplex.log.records"),
		QStringLiteral("1"), QStringLiteral("Записи журнала"));
	breadcrumbsCounter = metrics->counter(QStringLiteral("redcomplex.log.breadcrumbs"),
		QStringLiteral("1"), QStringLiteral("Записи breadcrumbs"));

	for (int index = 0; index < static_cast<int>(levelCounters.size()); index++) {
		levelCounters[index] = metrics->counter(QStringLiteral("redcomplex.log.records"),
			QStringLiteral("1"), QStringLiteral("Записи журнала"),
			{ { QStringLiteral("level"), logLevelName(static_cast<LogLevel>(index)) } });
	}

	metricsBound.store(true, std::memory_order_release);
}

LogService::LogService(QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
}

LogService::~LogService() {
	stop();
}

bool LogService::start(const LogServiceOptions& options) {
	if (d->running) {
		return true;
	}

	LogService* expected = nullptr;
	if (!gActiveService.compare_exchange_strong(expected, this,
			std::memory_order_acq_rel)) {
		d->lastError = QStringLiteral(
			"Обработчик журнала уже установлен другим экземпляром LogService.");
		return false;
	}

	d->options = options;
	d->ring = std::make_unique<LogRingBufferSink>(options.ringCapacity);
	d->redactor.setEnabled(options.redact);
	d->minimumLevel.store(static_cast<int>(options.minimumLevel),
		std::memory_order_relaxed);
	d->startedAt = QDateTime::currentDateTimeUtc();
	d->lastError.clear();

	qRegisterMetaType<LogRecord>("LogRecord");

	// Экземпляр уже активен, обработчик устанавливается последним: до этого
	// момента сообщения идут прежнему обработчику без потерь.
	d->previousHandler = qInstallMessageHandler(&diagMessageHandler);
	d->running = true;
	return true;
}

void LogService::stop() {
	if (!d->running) {
		return;
	}

	qInstallMessageHandler(d->previousHandler);
	d->previousHandler = nullptr;
	d->running = false;

	LogService* expected = this;
	gActiveService.compare_exchange_strong(expected, nullptr,
		std::memory_order_acq_rel);

	flush();
}

bool LogService::isRunning() const {
	return d->running;
}

bool LogService::enableFileLogging(const LogFileOptions& options) {
	if (!d->running) {
		d->lastError = QStringLiteral(
			"Журнал не запущен: файловый приёмник подключить нельзя.");
		return false;
	}

	LogRotatingFileSink::Options sinkOptions;
	sinkOptions.directory = options.directory;
	sinkOptions.baseName = options.baseName;
	sinkOptions.maxFileSizeBytes = options.maxFileSizeBytes;
	sinkOptions.maxFiles = options.maxFiles;

	auto sink = std::make_shared<LogRotatingFileSink>(sinkOptions);
	if (!sink->isValid()) {
		d->lastError = sink->errorString();
		return false;
	}

	{
		std::lock_guard<std::mutex> lock(d->sinkMutex);
		if (d->fileSink) {
			d->fileSink->flush();
		}
		d->fileSink = sink;
	}

	// Записи, попавшие в кольцевой буфер до подключения файла (старт
	// приложения), дописываем в файл: иначе начало журнала теряется.
	// Запись, пришедшая в этот момент, может попасть в файл дважды —
	// потеря начала журнала хуже дубликата.
	if (d->ring) {
		for (const auto& record : d->ring->records()) {
			sink->write(record);
		}
	}
	sink->flush();

	d->lastError.clear();
	return true;
}

void LogService::disableFileLogging() {
	std::lock_guard<std::mutex> lock(d->sinkMutex);
	if (d->fileSink) {
		d->fileSink->flush();
	}
	d->fileSink.reset();
}

bool LogService::isFileLogging() const {
	std::lock_guard<std::mutex> lock(d->sinkMutex);
	return d->fileSink != nullptr;
}

QString LogService::logDirectory() const {
	const auto sink = d->takeFileSink();
	return sink ? sink->directory() : QString();
}

QStringList LogService::logFiles() const {
	const auto sink = d->takeFileSink();
	return sink ? sink->files() : QStringList();
}

void LogService::setMinimumLevel(LogLevel level) {
	d->minimumLevel.store(static_cast<int>(level), std::memory_order_relaxed);
}

LogLevel LogService::minimumLevel() const {
	return static_cast<LogLevel>(d->minimumLevel.load(std::memory_order_relaxed));
}

void LogService::setRedactionEnabled(bool enabled) {
	d->redactor.setEnabled(enabled);
}

bool LogService::isRedactionEnabled() const {
	return d->redactor.isEnabled();
}

QVector<LogRecord> LogService::recentRecords() const {
	return d->ring ? d->ring->records() : QVector<LogRecord>();
}

int LogService::recentCapacity() const {
	return d->ring ? d->ring->capacity() : 0;
}

QStringList LogService::recentLines(int maxRecords) const {
	const auto records = recentRecords();
	const int start = (maxRecords > 0 && records.size() > maxRecords)
		? records.size() - maxRecords
		: 0;

	QStringList lines;
	lines.reserve(records.size() - start);
	for (int index = start; index < records.size(); index++) {
		lines.append(QString::fromUtf8(logRecordToJsonLine(records.at(index))));
	}
	return lines;
}

void LogService::flush() {
	if (const auto sink = d->takeFileSink()) {
		sink->flush();
	}
}

Breadcrumbs& LogService::breadcrumbs() {
	return d->breadcrumbs;
}

const Breadcrumbs& LogService::breadcrumbs() const {
	return d->breadcrumbs;
}

void LogService::addBreadcrumb(const QString& category, const QString& message,
	const QVariantMap& data) {
	d->breadcrumbs.add(category, message, data);

	if (!d->metricsBound.load(std::memory_order_relaxed)) {
		d->bindMetrics();
	}
	d->breadcrumbsCounter.add();
}

void LogService::enableBreadcrumbJournal(const QString& path) {
	d->breadcrumbs.enableJournal(path);
}

QString LogService::breadcrumbJournalPath() const {
	return d->breadcrumbs.journalPath();
}

QDateTime LogService::startedAt() const {
	return d->startedAt;
}

QString LogService::lastError() const {
	return d->lastError;
}

LogService* LogService::active() {
	return gActiveService.load(std::memory_order_acquire);
}

void LogService::writeQtMessage(QtMsgType type, const QMessageLogContext& context,
	const QString& message) {
	if (!d->running) {
		return;
	}

	const auto level = logLevelFromMessageType(type);
	const bool accepted = static_cast<int>(level)
		>= d->minimumLevel.load(std::memory_order_relaxed);

	if (accepted) {
		LogRecord record;
		record.sequence = d->sequence.fetch_add(1, std::memory_order_relaxed);
		record.timestamp = QDateTime::currentDateTimeUtc();
		record.level = level;
		record.category = QString::fromLatin1(context.category ? context.category : "");
		record.file = QString::fromUtf8(context.file ? context.file : "");
		record.line = context.line;
		record.threadId = currentThreadId();
		record.message = d->redactor.redact(message);

		if (d->ring) {
			d->ring->write(record);
		}

		if (const auto sink = d->takeFileSink()) {
			sink->write(record);
		}

		if (!d->metricsBound.load(std::memory_order_relaxed)) {
			d->bindMetrics();
		}
		if (d->recordsCounter.isValid()) {
			d->recordsCounter.add();
			d->levelCounters[static_cast<int>(level)].add();
		}

		emit recordWritten(record);
	}

	if (type == QtFatalMsg) {
		flush();
	}

	if (d->previousHandler) {
		d->previousHandler(type, context, message);
	}
	else if (type == QtFatalMsg) {
		std::abort();
	}
}
