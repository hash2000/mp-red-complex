#include "Libs/Diag/crash/crash_reporter.h"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

#ifdef Q_OS_WIN

/// Переполнение стека: обработчик ловит второе прохождение исключения и
/// снимает дамп живого процесса. Рекурсия не должна сворачиваться в цикл.
__declspec(noinline) int recurse(int depth) {
	volatile char buffer[4096];
	buffer[0] = static_cast<char>(depth);
	buffer[4095] = static_cast<char>(depth);

	if (depth > 1000000) {
		return 0;
	}

	return recurse(depth + 1) + buffer[1];
}

void crash(const QString& mode) {
	if (mode == QLatin1String("fast-fail")) {
		RaiseFailFastException(nullptr, nullptr, 0);
		return;
	}

	if (mode == QLatin1String("stack-overflow")) {
		recurse(0);
		return;
	}

	// По умолчанию — необработанное исключение доступа.
	RaiseException(0xC0000005u, 0, 0, nullptr);
}

#endif // Q_OS_WIN

} // namespace

/// Вспомогательный процесс для проверки отчёта о падении: ставит обработчик
/// и намеренно падает выбранным способом.
int main(int argc, char** argv) {
	QCoreApplication application(argc, argv);

	if (argc < 2) {
		return 2;
	}

	const QStringList arguments = QCoreApplication::arguments();
	const QString directory = arguments.value(1);
	const QString mode = arguments.value(2, QStringLiteral("access-violation"));

	CrashReporter reporter;

	CrashReporterOptions options;
	options.directory = directory;
	options.applicationName = QStringLiteral("crash-helper");
	options.version = QStringLiteral("test");
	options.hangTimeoutSeconds = 0;
	options.maxReports = 5;
	options.outOfProcess = true;

	if (!reporter.install(options)) {
		return 3;
	}

#ifdef Q_OS_WIN
	crash(mode);
#endif

	return 0;
}
