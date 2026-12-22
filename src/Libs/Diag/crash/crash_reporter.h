#pragma once
#include "Libs/Diag/crash/crash_report.h"

#include <QObject>
#include <QString>

#include <memory>
#include <optional>

class Breadcrumbs;

/// Параметры аварийного обработчика.
struct CrashReporterOptions {
	/// Каталог отчётов; обычно <профиль>/crashes.
	QString directory;
	QString applicationName;
	QString version;
	QString commit;
	/// Сколько последних отчётов хранить.
	int maxReports = 10;
	/// Полный дамп памяти: большой, но даёт значения переменных.
	bool fullMemory = false;
	/// Порог зависания интерфейса в секундах; 0 — watchdog выключен.
	int hangTimeoutSeconds = 20;
	/// Внешний обработчик: отладочный цикл и дамп живого процесса. Покрывает
	/// fast-fail и переполнение стека, которые не ловит SEH-фильтр.
	bool outOfProcess = true;
	/// Путь к обработчику; пусто — RedComplexCrashHandler.exe рядом с exe.
	QString handlerPath;
	/// Сколько ждать подключения обработчика при старте.
	int handlerReadyTimeoutMs = 3000;
};

/// Пишет minidump при необработанном исключении, вызове terminate и
/// зависании интерфейса; отчёты складываются рядом с профилем и переживают
/// перезапуск приложения.
///
/// Дампы пишутся внутри процесса (как в Breakpad): только так доступен
/// EXCEPTION_POINTERS, а с ним — исключение, адрес и модуль в дампе.
class CrashReporter final : public QObject {
	Q_OBJECT

public:
	explicit CrashReporter(QObject* parent = nullptr);
	~CrashReporter() override;

	CrashReporter(const CrashReporter&) = delete;
	CrashReporter& operator=(const CrashReporter&) = delete;

	bool install(const CrashReporterOptions& options);
	void uninstall();
	bool isInstalled() const;

	QString directory() const;

	/// true — падения пишет внешний обработчик (отладочный цикл), иначе
	/// используется внутрипроцессный SEH-фильтр.
	bool isOutOfProcess() const;
	QString handlerPath() const;

	/// Дампы WER, импортированные при старте (для журнала и диагностики).
	QVector<CrashReportInfo> importedWerDumps() const;

	/// Снимок текущего процесса без завершения: ручная диагностика,
	/// зависание и тесты.
	std::optional<CrashReportInfo> captureDump(const QString& kind,
		const QString& summary = {});

	QVector<CrashReportInfo> reports() const;
	/// Самый новый отчёт предыдущих запусков (до install текущей сессии).
	std::optional<CrashReportInfo> previousSessionReport() const;

	/// Журнал breadcrumbs на диске: переживает падение, попадает в архив.
	void setBreadcrumbsJournal(Breadcrumbs* breadcrumbs, const QString& path);

	/// Установленный обработчик падений; nullptr — обработчик не установлен.
	static CrashReporter* active();

signals:
	/// Зависание зафиксировано во время работы; сигнал приходит из
	/// watchdog-потока, подписчик получит его через соединение в очередь.
	void crashDetected(const CrashReportInfo& report);

private:
	class Private;
	std::unique_ptr<Private> d;
};
