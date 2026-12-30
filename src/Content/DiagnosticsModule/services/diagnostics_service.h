#pragma once
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>
#include <functional>

class QJsonObject;

class Resources;
class LogService;
class CrashReporter;

/// Сводка состояния диагностики для команды и документа.
struct DiagnosticsStatus {
	QString application;
	QString version;
	QString profile;
	QString logDirectory;
	QStringList logFiles;
	int logRecords = 0;
	int logCapacity = 0;
	QString breadcrumbJournal;
	QString crashDirectory;
	int crashReports = 0;
	QString lastCrashKind;
	QString lastCrashSummary;
	QString lastCrashDump;
	bool outOfProcess = false;
	bool werLocalDumpsConfigured = false;
	QString werDumpFolder;
	int werImported = 0;
	bool otlpEnabled = false;
	QString otlpEndpoint;
	int otlpIntervalSeconds = 0;
	qint64 otlpBatches = 0;
	qint64 otlpPoints = 0;
	qint64 otlpFailures = 0;
	QString otlpLastError;
	bool uploaderActive = false;
	QString uploaderEndpoint;
};

/// Связывает интерфейс и команды с журналом и аварийными отчётами.
///
/// Журнал и обработчик падений живут в `Libs/Diag` и создаются приложением
/// до команд, поэтому служба обращается к активным экземплярам, а не хранит
/// их копии: состояние всегда актуальное, а отсутствие журнала — корректный
/// случай (например, консольный сервер без файлового приёмника).
class DiagnosticsService final : public QObject {
	Q_OBJECT

public:
	explicit DiagnosticsService(Resources* resources = nullptr, QObject* parent = nullptr);
	~DiagnosticsService() override;

	LogService* log() const;
	CrashReporter* crashes() const;

	DiagnosticsStatus status() const;
	QStringList recentLogLines(int maxRecords = 50) const;

	/// Путь по умолчанию: <профиль>/diagnostics/diagnostics-<utc>.zip.
	QString defaultBundlePath() const;

	/// Собрать диагностический архив. false — журнал не запущен или запись
	/// не удалась (причина в error).
	bool buildBundle(const QString& archivePath, QString* error = nullptr);

	/// Дополнительная секция extraManifest внешнего сервиса (связка в Launcher).
	using BundleContributor = std::function<QJsonObject()>;
	void registerBundleContributor(const QString& key, const BundleContributor& contributor);
	void unregisterBundleContributor(const QString& key);

	/// Запустить отправку накопленных отчётов. false — приёмник не настроен.
	bool uploadPending();

private:
	class Private;
	std::unique_ptr<Private> d;
};
