#include "Libs/Diag/crash/crash_report.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QString>

#include <optional>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>
#endif

namespace {

#ifdef Q_OS_WIN

constexpr DWORD kFastFailCode = 0xC0000409u;      // STATUS_STACK_BUFFER_OVERRUN
constexpr DWORD kFailFastException = 0xC0000602u; // STATUS_FAIL_FAST_EXCEPTION
constexpr DWORD kStackOverflow = 0xC00000FDu;     // STATUS_STACK_OVERFLOW

/// Имя вида отчёта по коду исключения: от него зависит, как сбой показан
/// в диагностике и как его проверяет CI.
QString kindForCode(DWORD code) {
	if (code == kFastFailCode || code == kFailFastException) {
		return QStringLiteral("fast-fail");
	}
	if (code == kStackOverflow) {
		return QStringLiteral("stack-overflow");
	}
	return QStringLiteral("unhandled-exception");
}

/// Модуль, которому принадлежит адрес, — по снимку модулей целевого
/// процесса: в обработчике адрес исключения относится к чужому адресному
/// пространству, поэтому GetModuleHandle здесь неприменим.
QString moduleForAddress(DWORD processId, quintptr address) {
	const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32,
		processId);
	if (snapshot == INVALID_HANDLE_VALUE) {
		return {};
	}

	QString result;
	MODULEENTRY32W entry{};
	entry.dwSize = sizeof(entry);

	if (Module32FirstW(snapshot, &entry)) {
		do {
			const auto base = reinterpret_cast<quintptr>(entry.modBaseAddr);
			const quintptr size = entry.modBaseSize;
			if (address >= base && address < base + size) {
				result = QFileInfo(QString::fromWCharArray(entry.szExePath)).fileName();
				break;
			}
		} while (Module32NextW(snapshot, &entry));
	}

	CloseHandle(snapshot);
	return result;
}

bool writeMinidump(HANDLE process, DWORD processId, DWORD threadId,
	const EXCEPTION_RECORD& record, const QString& path, bool fullMemory) {
	const auto native = QDir::toNativeSeparators(path);
	const HANDLE file = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()),
		GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}

	auto type = static_cast<MINIDUMP_TYPE>(MiniDumpNormal
		| MiniDumpWithThreadInfo
		| MiniDumpWithUnloadedModules
		| MiniDumpWithProcessThreadData);

	if (fullMemory) {
		type = static_cast<MINIDUMP_TYPE>(type
			| MiniDumpWithFullMemory
			| MiniDumpWithFullMemoryInfo
			| MiniDumpWithHandleData);
	}

	// Контекст аварийного потока снимается, пока процесс ещё жив: на втором
	// проходе исключения поток приостановлен отладчиком, поэтому контекст
	// доступен, а в дампе появляется ExceptionStream.
	CONTEXT context{};
	context.ContextFlags = CONTEXT_ALL;

	const HANDLE thread = OpenThread(
		THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, threadId);
	const bool hasContext = thread != nullptr && GetThreadContext(thread, &context);
	if (thread) {
		CloseHandle(thread);
	}

	EXCEPTION_POINTERS pointers{};
	pointers.ExceptionRecord = const_cast<EXCEPTION_RECORD*>(&record);
	pointers.ContextRecord = &context;

	MINIDUMP_EXCEPTION_INFORMATION exceptionInformation{};
	exceptionInformation.ThreadId = threadId;
	exceptionInformation.ExceptionPointers = hasContext ? &pointers : nullptr;
	exceptionInformation.ClientPointers = FALSE;

	const BOOL result = MiniDumpWriteDump(process, processId, file, type,
		hasContext ? &exceptionInformation : nullptr, nullptr, nullptr);

	CloseHandle(file);
	return result != FALSE;
}

struct HandlerOptions {
	DWORD parentPid = 0;
	QString directory;
	QString application;
	QString version;
	QString commit;
	QString breadcrumbs;
	QString readyFile;
	int maxReports = 10;
	bool fullMemory = false;
};

void writeReadyFile(const QString& path, const QString& status) {
	if (path.isEmpty()) {
		return;
	}

	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		file.write(status.toUtf8());
	}
}

std::optional<CrashReportInfo> writeReport(const HandlerOptions& options, DWORD processId,
	DWORD threadId, const EXCEPTION_RECORD& record, const QString& dumpPath) {
	CrashReportInfo info;
	info.timestampMs = QDateTime::currentMSecsSinceEpoch();
	info.pid = processId;
	info.baseName = crashReportBaseName(info.timestampMs, info.pid);
	info.reportPath = QDir(options.directory).absoluteFilePath(info.baseName + QStringLiteral(".json"));
	info.dumpPath = QDir(options.directory).absoluteFilePath(info.baseName + QStringLiteral(".dmp"));
	info.kind = kindForCode(record.ExceptionCode);
	info.exceptionCode = static_cast<qint64>(record.ExceptionCode);
	info.exceptionAddress = QStringLiteral("0x%1")
		.arg(reinterpret_cast<quintptr>(record.ExceptionAddress), 0, 16);
	info.module = moduleForAddress(processId,
		reinterpret_cast<quintptr>(record.ExceptionAddress));
	info.application = options.application;
	info.version = options.version;
	info.commit = options.commit;
	info.breadcrumbs = options.breadcrumbs;

	if (info.kind == QLatin1String("stack-overflow")) {
		info.summary = QStringLiteral("Stack overflow 0x%1 in %2")
			.arg(record.ExceptionCode, 8, 16, QLatin1Char('0'))
			.arg(info.module.isEmpty() ? QStringLiteral("unknown module") : info.module);
	}
	else if (info.kind == QLatin1String("fast-fail")) {
		info.summary = QStringLiteral("Fast-fail exception 0x%1 in %2")
			.arg(record.ExceptionCode, 8, 16, QLatin1Char('0'))
			.arg(info.module.isEmpty() ? QStringLiteral("unknown module") : info.module);
	}
	else {
		info.summary = QStringLiteral("Unhandled exception 0x%1 in %2")
			.arg(record.ExceptionCode, 8, 16, QLatin1Char('0'))
			.arg(info.module.isEmpty() ? QStringLiteral("unknown module") : info.module);
	}

	info.dumpPath = dumpPath;

	QFile file(info.reportPath);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return std::nullopt;
	}

	file.write(QJsonDocument(info.toJson()).toJson(QJsonDocument::Indented));
	file.close();
	Q_UNUSED(threadId);

	return info;
}

void closeProcessInfoHandles(const CREATE_PROCESS_DEBUG_INFO& info) {
	if (info.hFile && info.hFile != INVALID_HANDLE_VALUE) {
		CloseHandle(info.hFile);
	}
	if (info.hProcess) {
		CloseHandle(info.hProcess);
	}
	if (info.hThread) {
		CloseHandle(info.hThread);
	}
}

/// Отладочный цикл: приложение живёт обычной жизнью, обработчик получает
/// вторые проходы исключений и снимает дамп живого процесса. Первые проходы
/// всегда отдаются приложению (DBG_EXCEPTION_NOT_HANDLED), поэтому SEH,
/// catch и vectored-обработчики работают как без отладчика.
int runDebugLoop(const HandlerOptions& options, HANDLE process) {
	bool dumped = false;
	DWORD exitCode = 0;

	DEBUG_EVENT event{};
	while (true) {
		if (!WaitForDebugEvent(&event, 1000)) {
			// Процесс мог завершиться без EXIT_PROCESS_DEBUG_EVENT.
			if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
				break;
			}
			continue;
		}

		DWORD status = DBG_CONTINUE;
		bool finished = false;

		switch (event.dwDebugEventCode) {
		case CREATE_PROCESS_DEBUG_EVENT:
			closeProcessInfoHandles(event.u.CreateProcessInfo);
			break;

		case LOAD_DLL_DEBUG_EVENT:
			if (event.u.LoadDll.hFile && event.u.LoadDll.hFile != INVALID_HANDLE_VALUE) {
				CloseHandle(event.u.LoadDll.hFile);
			}
			break;

		case EXCEPTION_DEBUG_EVENT: {
			const auto& record = event.u.Exception.ExceptionRecord;
			const bool firstChance = event.u.Exception.dwFirstChance != 0;

			// Точка останова отладчика (подключение, DebugBreak) не является
			// падением: пропускаем её, иначе приложение получит исключение.
			if (record.ExceptionCode == EXCEPTION_BREAKPOINT) {
				status = DBG_CONTINUE;
				break;
			}

			// Первый проход не перехватываем: приложение обрабатывает
			// исключение штатно (SEH, C++ catch, vectored handlers).
			if (!firstChance && !dumped) {
				const auto timestamp = QDateTime::currentMSecsSinceEpoch();
				const auto baseName = crashReportBaseName(timestamp,
					event.dwProcessId);
				const auto dumpPath = QDir(options.directory)
					.absoluteFilePath(baseName + QStringLiteral(".dmp"));

				if (writeMinidump(process, event.dwProcessId, event.dwThreadId, record,
						dumpPath, options.fullMemory)) {
					writeReport(options, event.dwProcessId, event.dwThreadId, record,
						dumpPath);
					dumped = true;
				}
			}

			status = DBG_EXCEPTION_NOT_HANDLED;
			break;
		}

		case EXIT_PROCESS_DEBUG_EVENT:
			exitCode = event.u.ExitProcess.dwExitCode;
			status = DBG_CONTINUE;
			finished = true;
			break;

		default:
			break;
		}

		ContinueDebugEvent(event.dwProcessId, event.dwThreadId, status);

		if (finished) {
			break;
		}
	}

	// Завершение без исключения (TerminateProcess, закрытие приложения) —
	// это не падение: отчёт не пишем, чтобы не засорять каталог.
	if (!dumped && exitCode >= 0xC0000000u && exitCode != 0xFFFFFFFFu) {
		CrashReportInfo info;
		info.timestampMs = QDateTime::currentMSecsSinceEpoch();
		info.pid = options.parentPid;
		info.baseName = crashReportBaseName(info.timestampMs, info.pid);
		info.reportPath = QDir(options.directory)
			.absoluteFilePath(info.baseName + QStringLiteral(".json"));
		info.dumpPath = QDir(options.directory)
			.absoluteFilePath(info.baseName + QStringLiteral(".dmp"));
		info.kind = QStringLiteral("terminated");
		info.exceptionCode = exitCode;
		info.application = options.application;
		info.version = options.version;
		info.commit = options.commit;
		info.breadcrumbs = options.breadcrumbs;
		info.summary = QStringLiteral("Process terminated with code 0x%1")
			.arg(exitCode, 8, 16, QLatin1Char('0'));

		QFile file(info.reportPath);
		if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			file.write(QJsonDocument(info.toJson()).toJson(QJsonDocument::Indented));
		}
	}

	return 0;
}

#endif // Q_OS_WIN

} // namespace

int main(int argc, char** argv) {
	QCoreApplication application(argc, argv);
	QCoreApplication::setApplicationName(QStringLiteral("RedComplexCrashHandler"));

	QCommandLineParser parser;
	parser.setApplicationDescription(QStringLiteral(
		"Обработчик падений RedComplex: отладочный цикл и minidump."));

	const QCommandLineOption parentOption(QStringLiteral("parent"),
		QStringLiteral("PID приложения."), QStringLiteral("pid"));
	const QCommandLineOption directoryOption(QStringLiteral("directory"),
		QStringLiteral("Каталог отчётов."), QStringLiteral("path"));
	const QCommandLineOption applicationOption(QStringLiteral("application"),
		QStringLiteral("Имя приложения."), QStringLiteral("name"));
	const QCommandLineOption versionOption(QStringLiteral("version"),
		QStringLiteral("Версия приложения."), QStringLiteral("version"));
	const QCommandLineOption commitOption(QStringLiteral("commit"),
		QStringLiteral("Коммит сборки."), QStringLiteral("commit"));
	const QCommandLineOption breadcrumbsOption(QStringLiteral("breadcrumbs"),
		QStringLiteral("Имя журнала breadcrumbs."), QStringLiteral("name"));
	const QCommandLineOption readyOption(QStringLiteral("ready"),
		QStringLiteral("Файл состояния подключения."), QStringLiteral("path"));
	const QCommandLineOption maxReportsOption(QStringLiteral("max-reports"),
		QStringLiteral("Сколько отчётов хранить."), QStringLiteral("count"));
	const QCommandLineOption fullMemoryOption(QStringLiteral("full-memory"),
		QStringLiteral("Полный дамп памяти: 1 или 0."), QStringLiteral("flag"));

	parser.addOptions({ parentOption, directoryOption, applicationOption, versionOption,
		commitOption, breadcrumbsOption, readyOption, maxReportsOption,
		fullMemoryOption });
	parser.process(application);

	HandlerOptions options;
	options.parentPid = parser.value(parentOption).toUInt();
	options.directory = parser.value(directoryOption);
	options.application = parser.value(applicationOption);
	options.version = parser.value(versionOption);
	options.commit = parser.value(commitOption);
	options.breadcrumbs = parser.value(breadcrumbsOption);
	options.readyFile = parser.value(readyOption);
	options.maxReports = parser.value(maxReportsOption).toInt();
	options.fullMemory = parser.value(fullMemoryOption) == QLatin1String("1");

	if (options.parentPid == 0 || options.directory.isEmpty()) {
		return 3;
	}

#ifdef Q_OS_WIN
	const HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ
		| SYNCHRONIZE, FALSE, options.parentPid);

	if (!process || WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
		writeReadyFile(options.readyFile, QStringLiteral("failed"));
		if (process) {
			CloseHandle(process);
		}
		return 2;
	}

	if (!DebugActiveProcess(options.parentPid)) {
		writeReadyFile(options.readyFile, QStringLiteral("failed"));
		CloseHandle(process);
		return 2;
	}

	DebugSetProcessKillOnExit(FALSE);

	if (!QDir().mkpath(options.directory)) {
		writeReadyFile(options.readyFile, QStringLiteral("failed"));
		DebugActiveProcessStop(options.parentPid);
		CloseHandle(process);
		return 2;
	}

	writeReadyFile(options.readyFile, QStringLiteral("ok"));

	const int result = runDebugLoop(options, process);
	DebugActiveProcessStop(options.parentPid);
	CloseHandle(process);
	Q_UNUSED(result);

	return 0;
#else
	Q_UNUSED(options);
	return 2;
#endif
}
