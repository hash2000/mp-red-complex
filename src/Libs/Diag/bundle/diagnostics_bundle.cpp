#include "Libs/Diag/bundle/diagnostics_bundle.h"
#include "Libs/Diag/bundle/diagnostics_zip_writer.h"
#include "Libs/Diag/bundle/environment_snapshot.h"
#include "Libs/Diag/log/log_record.h"
#include "Libs/Diag/log/log_service.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace {

QStringList baseNames(const QStringList& paths) {
	QStringList names;
	names.reserve(paths.size());
	for (const auto& path : paths) {
		// Полные пути содержат имя пользователя — в манифест идут только имена.
		names.append(QFileInfo(path).fileName());
	}
	return names;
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
	}

	return writer.writeTo(archivePath, error);
}
