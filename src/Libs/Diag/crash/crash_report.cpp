#include "Libs/Diag/crash/crash_report.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTimeZone>

#include <algorithm>

namespace {

constexpr auto kKindKey = "kind";
constexpr auto kSummaryKey = "summary";
constexpr auto kTimestampKey = "timestampMs";
constexpr auto kPidKey = "pid";
constexpr auto kExceptionCodeKey = "exceptionCode";
constexpr auto kExceptionAddressKey = "exceptionAddress";
constexpr auto kModuleKey = "module";
constexpr auto kApplicationKey = "application";
constexpr auto kVersionKey = "version";
constexpr auto kCommitKey = "commit";
constexpr auto kBreadcrumbsKey = "breadcrumbs";

} // namespace

QString crashReportBaseName(qint64 timestampMs, qint64 pid) {
	const auto timestamp = QDateTime::fromMSecsSinceEpoch(timestampMs, QTimeZone::UTC)
		.toString(QStringLiteral("yyyyMMdd-HHmmss"));
	return QStringLiteral("report-%1-%2").arg(timestamp).arg(pid);
}

QJsonObject CrashReportInfo::toJson() const {
	QJsonObject object;
	object.insert(QLatin1String(kKindKey), kind);
	object.insert(QLatin1String(kSummaryKey), summary);
	object.insert(QLatin1String(kTimestampKey), timestampMs);
	object.insert(QLatin1String(kPidKey), pid);
	object.insert(QLatin1String(kExceptionCodeKey), exceptionCode);
	object.insert(QLatin1String(kExceptionAddressKey), exceptionAddress);
	object.insert(QLatin1String(kModuleKey), module);
	object.insert(QLatin1String(kApplicationKey), application);
	object.insert(QLatin1String(kVersionKey), version);
	object.insert(QLatin1String(kCommitKey), commit);
	object.insert(QLatin1String(kBreadcrumbsKey), breadcrumbs);
	object.insert(QStringLiteral("hasDump"), hasDump());
	return object;
}

std::optional<CrashReportInfo> CrashReportInfo::fromJson(const QJsonObject& object,
	const QString& directory) {
	const auto kind = object.value(QLatin1String(kKindKey)).toString();
	if (kind.isEmpty()) {
		return std::nullopt;
	}

	CrashReportInfo info;
	info.kind = kind;
	info.summary = object.value(QLatin1String(kSummaryKey)).toString();
	info.timestampMs = static_cast<qint64>(object.value(QLatin1String(kTimestampKey)).toDouble());
	info.pid = static_cast<qint64>(object.value(QLatin1String(kPidKey)).toDouble());
	info.exceptionCode = static_cast<qint64>(
		object.value(QLatin1String(kExceptionCodeKey)).toDouble());
	info.exceptionAddress = object.value(QLatin1String(kExceptionAddressKey)).toString();
	info.module = object.value(QLatin1String(kModuleKey)).toString();
	info.application = object.value(QLatin1String(kApplicationKey)).toString();
	info.version = object.value(QLatin1String(kVersionKey)).toString();
	info.commit = object.value(QLatin1String(kCommitKey)).toString();
	info.breadcrumbs = object.value(QLatin1String(kBreadcrumbsKey)).toString();

	info.baseName = crashReportBaseName(info.timestampMs, info.pid);
	const QDir dir(directory);
	info.reportPath = dir.absoluteFilePath(info.baseName + QStringLiteral(".json"));
	info.dumpPath = dir.absoluteFilePath(info.baseName + QStringLiteral(".dmp"));

	return info;
}

std::optional<CrashReportInfo> CrashReportInfo::read(const QString& reportPath) {
	QFile file(reportPath);
	if (!file.open(QIODevice::ReadOnly)) {
		return std::nullopt;
	}

	QJsonParseError parseError{};
	const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
		return std::nullopt;
	}

	auto info = fromJson(document.object(), QFileInfo(reportPath).absolutePath());
	if (!info) {
		return std::nullopt;
	}

	// Имя файла — источник истины: обработчик мог записать отчёт с другим
	// набором полей, но пара json/dmp всегда называется одинаково.
	info->baseName = QFileInfo(reportPath).completeBaseName();
	info->reportPath = QFileInfo(reportPath).absoluteFilePath();
	info->dumpPath = QFileInfo(reportPath).absoluteDir()
		.absoluteFilePath(info->baseName + QStringLiteral(".dmp"));
	return info;
}

bool CrashReportInfo::hasDump() const {
	return !dumpPath.isEmpty() && QFileInfo::exists(dumpPath);
}

QVector<CrashReportInfo> scanCrashReports(const QString& directory) {
	QVector<CrashReportInfo> reports;

	const QDir dir(directory);
	const auto entries = dir.entryInfoList({ QStringLiteral("*.json") }, QDir::Files);
	for (const auto& entry : entries) {
		if (const auto report = CrashReportInfo::read(entry.absoluteFilePath())) {
			reports.append(*report);
		}
	}

	std::sort(reports.begin(), reports.end(),
		[](const CrashReportInfo& left, const CrashReportInfo& right) {
			return left.timestampMs > right.timestampMs;
		});

	return reports;
}

void pruneCrashReports(const QString& directory, int maxReports) {
	if (maxReports <= 0) {
		return;
	}

	const auto reports = scanCrashReports(directory);
	for (int index = maxReports; index < reports.size(); index++) {
		QFile::remove(reports.at(index).reportPath);
		QFile::remove(reports.at(index).dumpPath);
	}
}
