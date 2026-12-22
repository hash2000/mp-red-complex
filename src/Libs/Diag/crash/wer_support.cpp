#include "Libs/Diag/crash/wer_support.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <werapi.h>
#endif

namespace {

constexpr auto kLocalDumpsKey =
	L"SOFTWARE\\Microsoft\\Windows\\Windows Error Reporting\\LocalDumps";

#ifdef Q_OS_WIN

/// Строковое значение реестра с раскрытием переменных окружения.
QString readStringValue(HKEY key, const wchar_t* name) {
	DWORD type = 0;
	DWORD size = 0;
	if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS
		|| (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
		return {};
	}

	QVector<wchar_t> buffer(static_cast<int>(size / sizeof(wchar_t)) + 1, L'\0');
	if (RegQueryValueExW(key, name, nullptr, &type,
			reinterpret_cast<LPBYTE>(buffer.data()), &size) != ERROR_SUCCESS) {
		return {};
	}

	QString value = QString::fromWCharArray(buffer.constData());
	if (type == REG_EXPAND_SZ) {
		wchar_t expanded[1024] = {};
		if (ExpandEnvironmentStringsW(reinterpret_cast<LPCWSTR>(value.utf16()), expanded,
				1024) > 0) {
			value = QString::fromWCharArray(expanded);
		}
	}
	return value;
}

DWORD readDwordValue(HKEY key, const wchar_t* name, DWORD fallback) {
	DWORD type = 0;
	DWORD value = 0;
	DWORD size = sizeof(value);
	if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(&value),
			&size) != ERROR_SUCCESS || type != REG_DWORD) {
		return fallback;
	}
	return value;
}

HKEY openLocalDumpsKey(const wchar_t* subkey) {
	HKEY key = nullptr;
	if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0, KEY_READ | KEY_WOW64_64KEY,
			&key) != ERROR_SUCCESS) {
		return nullptr;
	}
	return key;
}

#endif // Q_OS_WIN

} // namespace

void WerSupport::prepareProcess() {
#ifdef Q_OS_WIN
	// Только флаг текущего процесса: диалоги WER не показываются, отчёт
	// при этом формируется как обычно.
	WerSetFlags(WER_FAULT_REPORTING_NO_UI);
#endif
}

QString WerSupport::defaultDumpFolder() {
	const auto localAppData = QStandardPaths::writableLocation(
		QStandardPaths::GenericDataLocation);
	return QDir(localAppData).absoluteFilePath(QStringLiteral("CrashDumps"));
}

WerSettings WerSupport::settings() {
	WerSettings result;
	result.dumpFolder = defaultDumpFolder();

#ifdef Q_OS_WIN
	const auto exeName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
	const auto perApplication = QString::fromWCharArray(kLocalDumpsKey)
		+ QLatin1Char('\\') + exeName;

	// Сначала ключ приложения, затем общий: приложение перекрывает общие
	// настройки WER.
	for (const auto& path : { perApplication.toStdWString(),
			std::wstring(kLocalDumpsKey) }) {
		const HKEY key = openLocalDumpsKey(path.c_str());
		if (!key) {
			continue;
		}

		const auto folder = readStringValue(key, L"DumpFolder");
		const auto type = readDwordValue(key, L"DumpType", 0);
		RegCloseKey(key);

		if (!folder.isEmpty()) {
			result.dumpFolder = folder;
		}
		if (type != 0) {
			result.dumpType = static_cast<int>(type);
		}
		result.localDumpsConfigured = true;
		break;
	}
#endif

	return result;
}

QVector<CrashReportInfo> WerSupport::importDumps(const QString& crashesDirectory,
	int maxReports, const WerSettings& settings) {
	QVector<CrashReportInfo> imported;

	const QDir folder(settings.dumpFolder);
	if (!folder.exists() || crashesDirectory.isEmpty()) {
		return imported;
	}

	const auto exeName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
	if (exeName.isEmpty()) {
		return imported;
	}

	const auto existing = scanCrashReports(crashesDirectory);

	const auto entries = folder.entryInfoList(
		{ exeName + QStringLiteral(".*.dmp") }, QDir::Files, QDir::Time | QDir::Reversed);
	for (const auto& entry : entries) {
		if (imported.size() >= qMax(1, maxReports)) {
			break;
		}

		// WER пишет <exe>.<pid>.dmp; pid нужен для сверки с отчётом обработчика.
		const auto suffix = entry.fileName().mid(exeName.size() + 1);
		const auto pidText = suffix.section(QLatin1Char('.'), 0, 0);
		bool pidOk = false;
		const auto pid = pidText.toLongLong(&pidOk);
		if (!pidOk) {
			continue;
		}

		const auto dumpTimestamp = entry.lastModified().toMSecsSinceEpoch();

		bool handled = false;
		for (const auto& report : existing) {
			if (report.pid == pid
				&& qAbs(report.timestampMs - dumpTimestamp) <= 120000) {
				handled = true;
				break;
			}
		}
		if (handled) {
			continue;
		}

		CrashReportInfo info;
		info.timestampMs = dumpTimestamp;
		info.pid = pid;
		info.baseName = QStringLiteral("wer-%1-%2")
			.arg(QDateTime::fromMSecsSinceEpoch(dumpTimestamp, QTimeZone::UTC)
				.toString(QStringLiteral("yyyyMMdd-HHmmss")))
			.arg(pid);
		info.reportPath = QDir(crashesDirectory)
			.absoluteFilePath(info.baseName + QStringLiteral(".json"));
		info.dumpPath = QDir(crashesDirectory)
			.absoluteFilePath(info.baseName + QStringLiteral(".dmp"));

		if (QFileInfo::exists(info.dumpPath)) {
			continue;
		}

		if (!QFile::copy(entry.absoluteFilePath(), info.dumpPath)) {
			continue;
		}

		info.kind = QStringLiteral("wer-dump");
		info.summary = QStringLiteral("Аварийный дамп WER: %1").arg(entry.fileName());
		info.application = QCoreApplication::applicationName();
		info.version = QCoreApplication::applicationVersion();

		QFile report(info.reportPath);
		if (!report.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			continue;
		}
		report.write(QJsonDocument(info.toJson()).toJson(QJsonDocument::Indented));
		report.close();

		imported.append(info);
	}

	return imported;
}
