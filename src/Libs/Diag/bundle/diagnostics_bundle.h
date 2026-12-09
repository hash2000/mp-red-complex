#pragma once
#include <QJsonObject>
#include <QString>

class LogService;

/// Запрос на сборку диагностического архива.
struct DiagnosticsBundleRequest {
	/// Путь к создаваемому .zip. Каталог создаётся при необходимости.
	QString archivePath;
	/// Дополнительные поля манифеста: профиль, версия контента, режим и т.п.
	QJsonObject extraManifest;
	/// Сколько последних записей журнала включить (0 — все из кольцевого буфера).
	int maxLogRecords = 4000;
	/// Приложить текущий файл журнала целиком.
	bool includeLogFiles = true;
	bool includeBreadcrumbs = true;
	/// Каталог отчётов о падениях; пусто — отчёты не включаются.
	QString crashDirectory;
	int maxCrashReports = 3;
};

/// Диагностический архив: manifest.json, logs/records.jsonl, текущий файл
/// журнала и breadcrumbs.json. Собирается без сервера — архив можно
/// отправить вручную.
class DiagnosticsBundle {
public:
	static QJsonObject buildManifest(const DiagnosticsBundleRequest& request,
		const LogService& log);

	static bool write(const DiagnosticsBundleRequest& request,
		const LogService& log, QString* error = nullptr);
};
