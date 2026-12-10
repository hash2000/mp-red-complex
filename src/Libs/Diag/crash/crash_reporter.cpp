#include "Libs/Diag/crash/crash_reporter.h"
#include "Libs/Diag/breadcrumbs/breadcrumbs.h"
#include "Libs/Diag/crash/wer_support.h"
#include "Libs/Diag/metrics/metrics_service.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <exception>
#include <string>
#include <thread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#endif

namespace {

std::atomic<CrashReporter*> gActiveReporter{ nullptr };

#ifdef Q_OS_WIN

constexpr qint64 kFiletimeUnixEpoch = 116444736000000000LL;

struct CrashFilterContext {
	wchar_t directory[1024] = {};
	char application[128] = {};
	char version[64] = {};
	char commit[64] = {};
	char breadcrumbs[128] = {};
	bool fullMemory = false;
	/// Ненулевое — обработчик установлен. Сбрасывается при входе, чтобы
	/// повторное падение внутри обработчика не зациклилось.
	volatile LONG active = 0;
};

CrashFilterContext gContext;
LPTOP_LEVEL_EXCEPTION_FILTER gPreviousFilter = nullptr;
std::terminate_handler gPreviousTerminate = nullptr;
#ifdef _MSC_VER
_purecall_handler gPreviousPurecall = nullptr;
#endif

/// Копирует строку, оставляя только символы, безопасные внутри JSON.
void copyAsciiSafe(char* destination, size_t capacity, const char* source) {
	if (capacity == 0) {
		return;
	}

	size_t written = 0;
	for (size_t index = 0; source && source[index] != '\0' && written + 1 < capacity; index++) {
		const auto symbol = static_cast<unsigned char>(source[index]);
		if (symbol < 0x20 || symbol == '"' || symbol == '\\' || symbol >= 0x7F) {
			continue;
		}
		destination[written++] = static_cast<char>(symbol);
	}
	destination[written] = '\0';
}

void copyAsciiSafe(char* destination, size_t capacity, const QString& source) {
	copyAsciiSafe(destination, capacity, source.toUtf8().constData());
}

qint64 currentTimeMs() {
	FILETIME fileTime{};
	GetSystemTimeAsFileTime(&fileTime);
	const auto ticks = (static_cast<qint64>(fileTime.dwHighDateTime) << 32)
		| fileTime.dwLowDateTime;
	return (ticks - kFiletimeUnixEpoch) / 10000;
}

bool writeMinidumpW(const wchar_t* path, EXCEPTION_POINTERS* exceptionPointers,
	bool fullMemory) {
	const auto file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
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

	MINIDUMP_EXCEPTION_INFORMATION exceptionInformation{};
	exceptionInformation.ThreadId = GetCurrentThreadId();
	exceptionInformation.ExceptionPointers = exceptionPointers;
	exceptionInformation.ClientPointers = FALSE;

	const auto result = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
		type, exceptionPointers ? &exceptionInformation : nullptr, nullptr, nullptr);

	CloseHandle(file);
	return result != FALSE;
}

/// Имя модуля, в котором произошло исключение. Пустая строка, если адрес
/// не принадлежит загруженному модулю.
void describeModule(const void* address, char* destination, size_t capacity) {
	destination[0] = '\0';
	if (!address) {
		return;
	}

	HMODULE module = nullptr;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
			reinterpret_cast<LPCWSTR>(address), &module)) {
		return;
	}

	wchar_t modulePath[MAX_PATH] = {};
	if (GetModuleFileNameW(module, modulePath, MAX_PATH) == 0) {
		return;
	}

	const auto* baseName = modulePath;
	for (const auto* symbol = modulePath; *symbol != L'\0'; symbol++) {
		if (*symbol == L'\\' || *symbol == L'/') {
			baseName = symbol + 1;
		}
	}

	const auto length = static_cast<int>(wcslen(baseName));
	WideCharToMultiByte(CP_UTF8, 0, baseName, length, destination,
		static_cast<int>(capacity) - 1, nullptr, nullptr);
	destination[qMin<size_t>(static_cast<size_t>(length), capacity - 1)] = '\0';
}

/// Запись отчёта из аварийного контекста: только Win32, без Qt и без
/// выделения памяти, чтобы пережить повреждённую кучу.
void writeCrashFromFilter(EXCEPTION_POINTERS* exceptionPointers, const char* kind,
	const char* summary) {
	const auto timestampMs = currentTimeMs();
	const auto pid = static_cast<qint64>(GetCurrentProcessId());

	FILETIME fileTime{};
	GetSystemTimeAsFileTime(&fileTime);
	SYSTEMTIME utc{};
	FileTimeToSystemTime(&fileTime, &utc);

	wchar_t baseName[96] = {};
	swprintf_s(baseName, L"report-%04u%02u%02u-%02u%02u%02u-%lld",
		static_cast<unsigned>(utc.wYear), static_cast<unsigned>(utc.wMonth),
		static_cast<unsigned>(utc.wDay), static_cast<unsigned>(utc.wHour),
		static_cast<unsigned>(utc.wMinute), static_cast<unsigned>(utc.wSecond),
		static_cast<long long>(pid));

	wchar_t dumpPath[1200] = {};
	wchar_t reportPath[1200] = {};
	swprintf_s(dumpPath, L"%s\\%s.dmp", gContext.directory, baseName);
	swprintf_s(reportPath, L"%s\\%s.json", gContext.directory, baseName);

	const bool dumped = writeMinidumpW(dumpPath, exceptionPointers, gContext.fullMemory);

	DWORD exceptionCode = 0;
	const auto* exceptionAddress = static_cast<const void*>(nullptr);
	char module[64] = {};
	if (exceptionPointers && exceptionPointers->ExceptionRecord) {
		exceptionCode = exceptionPointers->ExceptionRecord->ExceptionCode;
		exceptionAddress = exceptionPointers->ExceptionRecord->ExceptionAddress;
		describeModule(exceptionAddress, module, sizeof(module));
	}

	char addressText[32] = {};
	snprintf(addressText, sizeof(addressText), "0x%p", exceptionAddress);

	char buffer[1024] = {};
	const auto length = snprintf(buffer, sizeof(buffer),
		"{\"kind\":\"%s\",\"summary\":\"%s\",\"timestampMs\":%lld,\"pid\":%lld,"
		"\"exceptionCode\":%lu,\"exceptionAddress\":\"%s\",\"module\":\"%s\","
		"\"application\":\"%s\",\"version\":\"%s\",\"commit\":\"%s\","
		"\"breadcrumbs\":\"%s\",\"hasDump\":%s}",
		kind, summary, static_cast<long long>(timestampMs), static_cast<long long>(pid),
		static_cast<unsigned long>(exceptionCode), addressText, module,
		gContext.application, gContext.version, gContext.commit, gContext.breadcrumbs,
		dumped ? "true" : "false");

	if (length <= 0) {
		return;
	}

	const auto file = CreateFileW(reportPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		return;
	}

	DWORD written = 0;
	WriteFile(file, buffer, static_cast<DWORD>(qMin<size_t>(
		static_cast<size_t>(length), sizeof(buffer) - 1)), &written, nullptr);
	CloseHandle(file);
}

LONG WINAPI crashUnhandledExceptionFilter(EXCEPTION_POINTERS* exceptionPointers) {
	if (gContext.active == 0) {
		return gPreviousFilter ? gPreviousFilter(exceptionPointers) : EXCEPTION_CONTINUE_SEARCH;
	}

	gContext.active = 0;

	char summary[192] = {};
	DWORD exceptionCode = 0;
	char module[64] = {};
	if (exceptionPointers && exceptionPointers->ExceptionRecord) {
		exceptionCode = exceptionPointers->ExceptionRecord->ExceptionCode;
		describeModule(exceptionPointers->ExceptionRecord->ExceptionAddress, module,
			sizeof(module));
	}
	snprintf(summary, sizeof(summary), "Unhandled exception 0x%08lX in %s",
		static_cast<unsigned long>(exceptionCode),
		module[0] != '\0' ? module : "unknown module");

	writeCrashFromFilter(exceptionPointers, "unhandled-exception", summary);

	// Возврат EXCEPTION_EXECUTE_HANDLER передаёт процесс системному
	// обработчику: код завершения равен коду исключения.
	return EXCEPTION_EXECUTE_HANDLER;
}

void crashTerminateHandler() {
	if (gContext.active != 0) {
		gContext.active = 0;
		writeCrashFromFilter(nullptr, "terminate", "std::terminate called");
	}
	TerminateProcess(GetCurrentProcess(), 0xC0000409u);
}

#ifdef _MSC_VER
void crashPurecallHandler() {
	if (gContext.active != 0) {
		gContext.active = 0;
		writeCrashFromFilter(nullptr, "purecall", "Pure virtual function call");
	}
	TerminateProcess(GetCurrentProcess(), 0xC0000409u);
}
#endif

void installCrashFilter(const CrashReporterOptions& options, const QString& directory,
	const QString& breadcrumbsFile) {
	const auto nativeDirectory = QDir::toNativeSeparators(directory);
	wcsncpy_s(gContext.directory, nativeDirectory.toStdWString().c_str(),
		_TRUNCATE);

	copyAsciiSafe(gContext.application, sizeof(gContext.application),
		options.applicationName);
	copyAsciiSafe(gContext.version, sizeof(gContext.version), options.version);
	copyAsciiSafe(gContext.commit, sizeof(gContext.commit), options.commit);
	copyAsciiSafe(gContext.breadcrumbs, sizeof(gContext.breadcrumbs), breadcrumbsFile);
	gContext.fullMemory = options.fullMemory;

	gPreviousFilter = SetUnhandledExceptionFilter(&crashUnhandledExceptionFilter);
	gPreviousTerminate = std::set_terminate(&crashTerminateHandler);
#ifdef _MSC_VER
	gPreviousPurecall = _set_purecall_handler(&crashPurecallHandler);
#endif

	gContext.active = 1;
}

void uninstallCrashFilter() {
	gContext.active = 0;

	SetUnhandledExceptionFilter(gPreviousFilter);
	std::set_terminate(gPreviousTerminate);
#ifdef _MSC_VER
	_set_purecall_handler(gPreviousPurecall);
#endif

	gPreviousFilter = nullptr;
	gPreviousTerminate = nullptr;
#ifdef _MSC_VER
	gPreviousPurecall = nullptr;
#endif
}

#else

void installCrashFilter(const CrashReporterOptions&, const QString&, const QString&) { }
void uninstallCrashFilter() { }

#endif // Q_OS_WIN

} // namespace

class CrashReporter::Private {
public:
	CrashReporter* q = nullptr;
	CrashReporterOptions options;
	QString directory;
	QString breadcrumbsFile;
	Breadcrumbs* breadcrumbs = nullptr;
	qint64 sessionStartedMs = 0;
	bool installed = false;

	QTimer* heartbeatTimer = nullptr;
	std::atomic<quint64> heartbeat{ 0 };
	std::atomic<bool> stopping{ false };
	std::atomic<bool> hangReported{ false };
	std::thread watchdog;

	QProcess* handlerProcess = nullptr;
	QString readyFile;
	bool outOfProcess = false;
	bool filtersInstalled = false;
	QVector<CrashReportInfo> importedWerDumps;

	std::optional<CrashReportInfo> writeReport(const QString& kind, const QString& summary);
	void startWatchdog();
	void stopWatchdog();
	bool startHandler(const QString& breadcrumbsFile);
	void stopHandler();
};

std::optional<CrashReportInfo> CrashReporter::Private::writeReport(const QString& kind,
	const QString& summary) {
	if (directory.isEmpty()) {
		return std::nullopt;
	}

	CrashReportInfo info;
	info.timestampMs = QDateTime::currentMSecsSinceEpoch();
	info.pid = QCoreApplication::applicationPid();
	info.baseName = crashReportBaseName(info.timestampMs, info.pid);
	info.reportPath = QDir(directory).absoluteFilePath(info.baseName + QStringLiteral(".json"));
	info.dumpPath = QDir(directory).absoluteFilePath(info.baseName + QStringLiteral(".dmp"));
	info.kind = kind;
	info.summary = summary;
	info.application = options.applicationName;
	info.version = options.version;
	info.commit = options.commit;
	info.breadcrumbs = breadcrumbsFile;

#ifdef Q_OS_WIN
	const auto native = QDir::toNativeSeparators(info.dumpPath);
	if (!writeMinidumpW(reinterpret_cast<const wchar_t*>(native.utf16()), nullptr,
			options.fullMemory)) {
		return std::nullopt;
	}
#endif

	QSaveFile file(info.reportPath);
	if (!file.open(QIODevice::WriteOnly)) {
		return std::nullopt;
	}
	file.write(QJsonDocument(info.toJson()).toJson(QJsonDocument::Indented));
	if (!file.commit()) {
		return std::nullopt;
	}

	if (auto* metrics = MetricsService::active()) {
		metrics->addCounter(QStringLiteral("redcomplex.crash.reports"), 1,
			QStringLiteral("1"), QStringLiteral("Отчёты о падениях"),
			{ { QStringLiteral("kind"), kind } });
	}

	return info;
}

void CrashReporter::Private::startWatchdog() {
	heartbeatTimer = new QTimer(q);
	heartbeatTimer->setInterval(500);
	heartbeatTimer->setTimerType(Qt::CoarseTimer);
	QObject::connect(heartbeatTimer, &QTimer::timeout, q, [this] {
		heartbeat.fetch_add(1, std::memory_order_relaxed);
	});
	heartbeatTimer->start();

	stopping = false;
	watchdog = std::thread([this] {
		using namespace std::chrono_literals;

		quint64 lastSeen = 0;
		auto lastChange = std::chrono::steady_clock::now();

		while (!stopping.load(std::memory_order_relaxed)) {
			std::this_thread::sleep_for(1000ms);
			if (stopping.load(std::memory_order_relaxed)) {
				break;
			}

			const auto current = heartbeat.load(std::memory_order_relaxed);
			const auto now = std::chrono::steady_clock::now();

			// Первый такт ещё не пришёл: цикл событий не запущен, судить рано.
			if (current == 0) {
				continue;
			}

			if (current != lastSeen) {
				lastSeen = current;
				lastChange = now;
				continue;
			}

			if (now - lastChange < std::chrono::seconds(options.hangTimeoutSeconds)) {
				continue;
			}

			if (hangReported.exchange(true)) {
				continue;
			}

			const auto report = writeReport(QStringLiteral("hang"),
				QStringLiteral("UI thread is not responding for %1 s")
					.arg(options.hangTimeoutSeconds));
			if (report) {
				emit q->crashDetected(*report);
			}
			lastChange = now;
		}
	});
}

void CrashReporter::Private::stopWatchdog() {
	stopping = true;
	if (watchdog.joinable()) {
		watchdog.join();
	}

	if (heartbeatTimer) {
		heartbeatTimer->stop();
		heartbeatTimer->deleteLater();
		heartbeatTimer = nullptr;
	}
}

bool CrashReporter::Private::startHandler(const QString& breadcrumbsName) {
	if (!options.outOfProcess) {
		return false;
	}

	auto path = options.handlerPath;
	if (path.isEmpty()) {
		path = QDir(QCoreApplication::applicationDirPath())
			.absoluteFilePath(QStringLiteral("RedComplexCrashHandler.exe"));
	}

	if (!QFileInfo::exists(path)) {
		qInfo() << "Crash handler is not found:" << path;
		return false;
	}

	readyFile = QDir(directory)
		.absoluteFilePath(QStringLiteral(".handler-%1.ready")
			.arg(QCoreApplication::applicationPid()));
	QFile::remove(readyFile);

	handlerProcess = new QProcess(q);
	handlerProcess->setProgram(path);
	handlerProcess->setWorkingDirectory(directory);

	QStringList arguments{
		QStringLiteral("--parent"), QString::number(QCoreApplication::applicationPid()),
		QStringLiteral("--directory"), directory,
		QStringLiteral("--application"), options.applicationName,
		QStringLiteral("--version"), options.version,
		QStringLiteral("--commit"), options.commit,
		QStringLiteral("--breadcrumbs"), breadcrumbsName,
		QStringLiteral("--ready"), readyFile,
		QStringLiteral("--max-reports"), QString::number(options.maxReports),
		QStringLiteral("--full-memory"), options.fullMemory
			? QStringLiteral("1") : QStringLiteral("0"),
	};
	handlerProcess->setArguments(arguments);
	handlerProcess->start();

	if (!handlerProcess->waitForStarted(3000)) {
		qWarning() << "Crash handler did not start:" << path;
		stopHandler();
		return false;
	}

	// Готовность обработчика подтверждается файлом: успешное подключение
	// отладчика нельзя узнать по коду возврата живого процесса.
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < qMax(options.handlerReadyTimeoutMs, 100)) {
		if (QFileInfo::exists(readyFile)) {
			QFile file(readyFile);
			if (file.open(QIODevice::ReadOnly)) {
				const auto status = QString::fromUtf8(file.readAll()).trimmed();
				QFile::remove(readyFile);
				if (status == QLatin1String("ok")) {
					readyFile.clear();
					qInfo().noquote() << "Crash handler attached:" << path;
					return true;
				}
			}
			break;
		}

		if (handlerProcess->state() == QProcess::NotRunning) {
			break;
		}

		QThread::msleep(10);
	}

	qInfo() << "Crash handler is not available, using in-process dump:" << path;
	stopHandler();
	return false;
}

void CrashReporter::Private::stopHandler() {
	if (handlerProcess) {
		if (handlerProcess->state() != QProcess::NotRunning) {
			handlerProcess->kill();
			handlerProcess->waitForFinished(2000);
		}
		delete handlerProcess;
		handlerProcess = nullptr;
	}

	if (!readyFile.isEmpty()) {
		QFile::remove(readyFile);
		readyFile.clear();
	}

	outOfProcess = false;
}

CrashReporter::CrashReporter(QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
}

CrashReporter::~CrashReporter() {
	uninstall();
}

bool CrashReporter::install(const CrashReporterOptions& options) {
	if (d->installed) {
		return true;
	}

	if (options.directory.trimmed().isEmpty()) {
		return false;
	}

	if (!QDir().mkpath(options.directory)) {
		return false;
	}

	d->options = options;
	d->directory = QDir(options.directory).absolutePath();
	d->sessionStartedMs = QDateTime::currentMSecsSinceEpoch();

	// Диалоги WER не должны блокировать автоматические запуски.
	WerSupport::prepareProcess();

	// Дампы WER от прошлых падений (например, fast-fail без обработчика)
	// попадают в общий каталог отчётов и дальше в архив.
	d->importedWerDumps = WerSupport::importDumps(d->directory,
		qMin(options.maxReports, 5), WerSupport::settings());
	if (!d->importedWerDumps.isEmpty()) {
		qInfo() << "Crash reports: imported WER dumps:" << d->importedWerDumps.size();

		if (auto* metrics = MetricsService::active()) {
			metrics->addCounter(QStringLiteral("redcomplex.crash.wer_imported"),
				d->importedWerDumps.size(), QStringLiteral("1"),
				QStringLiteral("Импортированные дампы WER"));
		}
	}

	pruneCrashReports(d->directory, options.maxReports);

	const auto breadcrumbsFile = d->breadcrumbsFile.isEmpty()
		? QString()
		: QFileInfo(d->breadcrumbsFile).fileName();

	d->outOfProcess = d->startHandler(breadcrumbsFile);
	if (!d->outOfProcess) {
		installCrashFilter(options, d->directory, breadcrumbsFile);
		d->filtersInstalled = true;
	}

	qRegisterMetaType<CrashReportInfo>("CrashReportInfo");
	d->installed = true;
	gActiveReporter.store(this, std::memory_order_release);

	if (options.hangTimeoutSeconds > 0) {
		d->startWatchdog();
	}

	return true;
}

void CrashReporter::uninstall() {
	if (!d->installed && !d->heartbeatTimer) {
		return;
	}

	d->stopWatchdog();

	if (d->filtersInstalled) {
		uninstallCrashFilter();
		d->filtersInstalled = false;
	}

	d->stopHandler();
	d->installed = false;

	CrashReporter* expected = this;
	gActiveReporter.compare_exchange_strong(expected, nullptr,
		std::memory_order_acq_rel);
}

bool CrashReporter::isInstalled() const {
	return d->installed;
}

QString CrashReporter::directory() const {
	return d->directory;
}

bool CrashReporter::isOutOfProcess() const {
	return d->outOfProcess;
}

QString CrashReporter::handlerPath() const {
	if (!d->options.handlerPath.isEmpty()) {
		return d->options.handlerPath;
	}

	return QDir(QCoreApplication::applicationDirPath())
		.absoluteFilePath(QStringLiteral("RedComplexCrashHandler.exe"));
}

QVector<CrashReportInfo> CrashReporter::importedWerDumps() const {
	return d->importedWerDumps;
}

CrashReporter* CrashReporter::active() {
	return gActiveReporter.load(std::memory_order_acquire);
}

std::optional<CrashReportInfo> CrashReporter::captureDump(const QString& kind,
	const QString& summary) {
	if (d->directory.isEmpty()) {
		return std::nullopt;
	}

	auto report = d->writeReport(kind, summary);
	if (report) {
		pruneCrashReports(d->directory, d->options.maxReports);
	}
	return report;
}

QVector<CrashReportInfo> CrashReporter::reports() const {
	return scanCrashReports(d->directory);
}

std::optional<CrashReportInfo> CrashReporter::previousSessionReport() const {
	const auto all = reports();
	for (const auto& report : all) {
		if (d->sessionStartedMs > 0 && report.timestampMs < d->sessionStartedMs) {
			return report;
		}
	}
	return std::nullopt;
}

void CrashReporter::setBreadcrumbsJournal(Breadcrumbs* breadcrumbs, const QString& path) {
	d->breadcrumbs = breadcrumbs;
	d->breadcrumbsFile = path;

	if (breadcrumbs && !path.isEmpty()) {
		breadcrumbs->enableJournal(path);
	}

	// Обработчик уже установлен — обновляем имя журнала для отчётов.
	if (d->installed) {
#ifdef Q_OS_WIN
		copyAsciiSafe(gContext.breadcrumbs, sizeof(gContext.breadcrumbs),
			QFileInfo(path).fileName());
#endif
	}
}
