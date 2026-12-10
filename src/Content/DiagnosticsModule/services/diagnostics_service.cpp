#include "Content/DiagnosticsModule/services/diagnostics_service.h"
#include "Libs/Diag/bundle/diagnostics_bundle.h"
#include "Libs/Diag/crash/crash_reporter.h"
#include "Libs/Diag/crash/crash_uploader.h"
#include "Libs/Diag/crash/wer_support.h"
#include "Libs/Diag/log/log_service.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/Resources/resources.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>

class DiagnosticsService::Private {
public:
	Resources* resources = nullptr;

	QString profilePath() const {
		if (!resources) {
			return {};
		}

		const auto path = resources->currentProfilePath();
		return path ? path->absolutePath() : QString();
	}
};

DiagnosticsService::DiagnosticsService(Resources* resources, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->resources = resources;
}

DiagnosticsService::~DiagnosticsService() = default;

LogService* DiagnosticsService::log() const {
	return LogService::active();
}

CrashReporter* DiagnosticsService::crashes() const {
	return CrashReporter::active();
}

DiagnosticsStatus DiagnosticsService::status() const {
	DiagnosticsStatus result;

	result.application = QCoreApplication::applicationName();
	result.version = QCoreApplication::applicationVersion();
	result.profile = d->profilePath();

	if (const auto* service = log()) {
		result.logDirectory = service->logDirectory();
		result.logFiles = service->logFiles();
		result.logRecords = service->recentRecords().size();
		result.logCapacity = service->recentCapacity();
		result.breadcrumbJournal = service->breadcrumbJournalPath();
	}

	if (const auto* reporter = crashes()) {
		result.crashDirectory = reporter->directory();
		result.outOfProcess = reporter->isOutOfProcess();
		result.werImported = reporter->importedWerDumps().size();

		const auto reports = reporter->reports();
		result.crashReports = reports.size();

		if (!reports.isEmpty()) {
			const auto& last = reports.first();
			result.lastCrashKind = last.kind;
			result.lastCrashSummary = last.summary;
			result.lastCrashDump = last.dumpPath;
		}
	}

	const auto wer = WerSupport::settings();
	result.werLocalDumpsConfigured = wer.localDumpsConfigured;
	result.werDumpFolder = wer.dumpFolder;

	if (const auto* metrics = MetricsService::active()) {
		result.otlpEnabled = metrics->isExporting();
		result.otlpEndpoint = metrics->endpoint();
		result.otlpIntervalSeconds = metrics->intervalSeconds();
		result.otlpBatches = metrics->exportedBatches();
		result.otlpPoints = metrics->exportedPoints();
		result.otlpFailures = metrics->failedBatches();
		result.otlpLastError = metrics->lastError();
	}

	if (const auto* uploader = CrashReportUploader::active()) {
		result.uploaderActive = uploader->isActive();
		result.uploaderEndpoint = uploader->endpoint().toString();
	}

	return result;
}

QStringList DiagnosticsService::recentLogLines(int maxRecords) const {
	const auto* service = log();
	return service ? service->recentLines(maxRecords) : QStringList();
}

QString DiagnosticsService::defaultBundlePath() const {
	const auto profile = d->profilePath();
	const auto directory = profile.isEmpty()
		? QDir(QDir::tempPath()).absoluteFilePath(QStringLiteral("redcomplex"))
		: QDir(profile).absoluteFilePath(QStringLiteral("diagnostics"));

	const auto name = QStringLiteral("diagnostics-%1.zip")
		.arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));

	return QDir(directory).absoluteFilePath(name);
}

bool DiagnosticsService::buildBundle(const QString& archivePath, QString* error) {
	const auto* service = log();
	if (!service) {
		if (error) {
			*error = QStringLiteral("Журнал не запущен: диагностический архив собрать нельзя.");
		}
		return false;
	}

	DiagnosticsBundleRequest request;
	request.archivePath = archivePath;
	request.crashDirectory = crashes() ? crashes()->directory() : QString();
	request.maxLogRecords = 4000;

	QJsonObject extra;
	const auto profile = d->profilePath();
	if (!profile.isEmpty()) {
		// В манифест — только имя профиля: полный путь содержит имя пользователя.
		extra.insert(QStringLiteral("profile"), QFileInfo(profile).fileName());
	}
	if (const auto* reporter = crashes()) {
		const auto previous = reporter->previousSessionReport();
		extra.insert(QStringLiteral("previousCrash"),
			previous ? previous->kind : QString());
	}
	request.extraManifest = extra;

	return DiagnosticsBundle::write(request, *service, error);
}

bool DiagnosticsService::uploadPending() {
	auto* uploader = CrashReportUploader::active();
	if (!uploader) {
		return false;
	}

	uploader->uploadPending();
	return true;
}
