#pragma once
#include "Libs/Diag/crash/crash_report.h"

#include <QString>
#include <QVector>

/// Настройки Windows Error Reporting для текущего приложения.
struct WerSettings {
	/// WER настроен писать локальные дампы (общий ключ или ключ приложения).
	bool localDumpsConfigured = false;
	/// Каталог, куда WER складывает дампы.
	QString dumpFolder;
	/// Тип дампа из реестра: 1 — mini, 2 — full; 0 — не задан.
	int dumpType = 0;
};

/// Связка с Windows Error Reporting.
///
/// WER — вторая линия после внешнего обработчика: если обработчик не
/// подключился (например, приложение уже под отладчиком) или упало раньше,
/// WER пишет дамп сам. Настройка LocalDumps требует прав администратора,
/// поэтому приложение только читает настройки и импортирует готовые дампы,
/// а включает их скрипт `scripts/enable-wer-dumps.ps1`.
class WerSupport {
public:
	/// Убрать диалоги WER у текущего процесса: падение не должно блокировать
	/// автоматические запуски.
	static void prepareProcess();

	static WerSettings settings();

	/// Каталог WER по умолчанию (`%LOCALAPPDATA%\CrashDumps`).
	static QString defaultDumpFolder();

	/// Импорт дампов WER: копирует дамп в каталог отчётов и пишет JSON того же
	/// формата, что и обработчик. Дампы, для которых уже есть отчёт обработчика
	/// (тот же pid и близкое время), пропускаются.
	static QVector<CrashReportInfo> importDumps(const QString& crashesDirectory,
		int maxReports, const WerSettings& settings);
};
