#include "Libs/Diag/crash/crash_reporter.h"

#include <QCoreApplication>
#include <QString>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

/// Вспомогательный процесс для проверки аварийного отчёта: ставит обработчик
/// и намеренно падает необработанным исключением.
int main(int argc, char** argv) {
	QCoreApplication application(argc, argv);

	if (argc < 2) {
		return 2;
	}

	CrashReporter reporter;

	CrashReporterOptions options;
	options.directory = QString::fromLocal8Bit(argv[1]);
	options.applicationName = QStringLiteral("crash-helper");
	options.version = QStringLiteral("test");
	options.hangTimeoutSeconds = 0;
	options.maxReports = 5;

	if (!reporter.install(options)) {
		return 3;
	}

#ifdef Q_OS_WIN
	RaiseException(0xC0000005u, 0, 0, nullptr);
#endif

	return 0;
}
