#pragma once
#include <QJsonObject>
#include <QMetaType>
#include <QString>
#include <QVector>

#include <optional>

/// Описание отчёта о падении: пара <base>.json + <base>.dmp в каталоге отчётов.
/// JSON пишется и в аварийном обработчике (только Win32, без Qt), поэтому
/// набор ключей фиксирован.
struct CrashReportInfo {
	QString baseName;
	QString reportPath;
	QString dumpPath;
	/// unhandled-exception | terminate | purecall | hang | manual
	QString kind;
	QString summary;
	qint64 timestampMs = 0;
	qint64 pid = 0;
	qint64 exceptionCode = 0;
	QString exceptionAddress;
	QString module;
	QString application;
	QString version;
	QString commit;
	QString breadcrumbs;

	QJsonObject toJson() const;
	static std::optional<CrashReportInfo> fromJson(const QJsonObject& object,
		const QString& directory);
	static std::optional<CrashReportInfo> read(const QString& reportPath);

	bool hasDump() const;
};

/// Имя отчёта: report-<utc>-<pid>. Одинаково строится в аварийном
/// обработчике и в обычном коде, поэтому пары json/dmp всегда совпадают.
QString crashReportBaseName(qint64 timestampMs, qint64 pid);

/// Все отчёты каталога, от новых к старым.
QVector<CrashReportInfo> scanCrashReports(const QString& directory);

/// Оставляет maxReports самых новых отчётов, остальные удаляет.
void pruneCrashReports(const QString& directory, int maxReports);

Q_DECLARE_METATYPE(CrashReportInfo)
