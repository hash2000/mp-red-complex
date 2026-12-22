#include "Libs/Diag/bundle/diagnostics_bundle.h"
#include "Libs/Diag/bundle/diagnostics_zip_writer.h"
#include "Libs/Diag/bundle/environment_snapshot.h"
#include "Libs/Diag/crash/crash_report.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/Diag/log/log_record.h"
#include "Libs/Diag/log/log_service.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace {

constexpr qint64 kMaxDumpBytes = 64 * 1024 * 1024;

QStringList baseNames(const QStringList& paths) {
	QStringList names;
	names.reserve(paths.size());
	for (const auto& path : paths) {
		// Полные пути содержат имя пользователя — в манифест идут только имена.
		names.append(QFileInfo(path).fileName());
	}
	return names;
}

QJsonArray crashSummary(const QString& directory, int maxReports) {
	QJsonArray array;
	const auto reports = scanCrashReports(directory);
	for (int index = 0; index < reports.size() && index < maxReports; index++) {
		const auto& report = reports.at(index);
		QJsonObject object;
		object.insert(QStringLiteral("kind"), report.kind);
		object.insert(QStringLiteral("summary"), report.summary);
		object.insert(QStringLiteral("timestampMs"), report.timestampMs);
		object.insert(QStringLiteral("hasDump"), report.hasDump());
		array.append(object);
	}
	return array;
}

} // namespace

QJsonObject DiagnosticsBundle::buildManifest(
	const DiagnosticsBundleRequest& request, const LogService& log) {
	QJsonObject manifest = EnvironmentSnapshot::collect();

	manifest.insert(QStringLiteral("bundle.version"), 1);
	manifest.insert(QStringLiteral("bundle.createdAt"),
		QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));

	if (log.startedAt().isValid()) {
		manifest.insert(QStringLiteral("session.startedAt"),
			log.startedAt().toString(Qt::ISODateWithMs));
		manifest.insert(QStringLiteral("session.uptimeSeconds"),
			static_cast<qint64>(log.startedAt().secsTo(QDateTime::currentDateTimeUtc())));
	}

	manifest.insert(QStringLiteral("log.level"), logLevelName(log.minimumLevel()));
	manifest.insert(QStringLiteral("log.records"), log.recentRecords().size());
	manifest.insert(QStringLiteral("log.files"),
		QJsonArray::fromStringList(baseNames(log.logFiles())));
	manifest.insert(QStringLiteral("breadcrumbs"), log.breadcrumbs().size());
	manifest.insert(QStringLiteral("redaction"), log.isRedactionEnabled());

	if (!request.crashDirectory.isEmpty()) {
		manifest.insert(QStringLiteral("crash.reports"),
			crashSummary(request.crashDirectory, request.maxCrashReports));
	}

	if (!request.extraManifest.isEmpty()) {
		manifest.insert(QStringLiteral("extra"), request.extraManifest);
	}

	return manifest;
}

bool DiagnosticsBundle::write(const DiagnosticsBundleRequest& request,
	const LogService& log, QString* error) {
	if (request.archivePath.trimmed().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Путь к диагностическому архиву не задан.");
		}
		return false;
	}

	const auto archivePath = QFileInfo(request.archivePath).absoluteFilePath();
	if (!QDir().mkpath(QFileInfo(archivePath).absolutePath())) {
		if (error) {
			*error = QStringLiteral("Не удалось создать каталог для архива: %1")
				.arg(QFileInfo(archivePath).absolutePath());
		}
		return false;
	}

	DiagnosticsZipWriter writer;

	const auto manifest = buildManifest(request, log);
	writer.addTextFile(QStringLiteral("manifest.json"),
		QString::fromUtf8(QJsonDocument(manifest).toJson(QJsonDocument::Indented)));

	auto records = log.recentRecords();
	if (request.maxLogRecords > 0 && records.size() > request.maxLogRecords) {
		records = records.mid(records.size() - request.maxLogRecords);
	}

	QString lines;
	for (const auto& record : records) {
		lines.append(QString::fromUtf8(logRecordToJsonLine(record)));
		lines.append(QLatin1Char('\n'));
	}
	writer.addTextFile(QStringLiteral("logs/records.jsonl"), lines);

	if (request.includeLogFiles) {
		for (const auto& path : log.logFiles()) {
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly)) {
				continue;
			}

			writer.addFile(QStringLiteral("logs/") + QFileInfo(path).fileName(),
				file.readAll());
		}
	}

	if (request.includeBreadcrumbs) {
		writer.addTextFile(QStringLiteral("breadcrumbs.json"),
			QString::fromUtf8(QJsonDocument(log.breadcrumbs().toJson())
				.toJson(QJsonDocument::Indented)));

		if (const auto journal = log.breadcrumbJournalPath(); !journal.isEmpty()) {
			QFile journalFile(journal);
			if (journalFile.open(QIODevice::ReadOnly)) {
				writer.addFile(QStringLiteral("crashes/") + QFileInfo(journal).fileName(),
					journalFile.readAll());
			}
		}
	}

	if (!request.crashDirectory.isEmpty()) {
		const auto reports = scanCrashReports(request.crashDirectory);
		for (int index = 0; index < reports.size() && index < request.maxCrashReports; index++) {
			const auto& report = reports.at(index);

			QFile reportFile(report.reportPath);
			if (reportFile.open(QIODevice::ReadOnly)) {
				writer.addFile(
					QStringLiteral("crashes/") + QFileInfo(report.reportPath).fileName(),
					reportFile.readAll());
			}

			if (!report.hasDump() || QFileInfo(report.dumpPath).size() > kMaxDumpBytes) {
				continue;
			}

			QFile dumpFile(report.dumpPath);
			if (dumpFile.open(QIODevice::ReadOnly)) {
				writer.addFile(
					QStringLiteral("crashes/") + QFileInfo(report.dumpPath).fileName(),
					dumpFile.readAll());
			}
		}
	}

	const bool written = writer.writeTo(archivePath, error);
	if (written) {
		if (auto* metrics = MetricsService::active()) {
			metrics->addCounter(QStringLiteral("redcomplex.bundle.created"), 1,
				QStringLiteral("1"), QStringLiteral("Собранные диагностические архивы"));
		}
	}

	return written;
}
