#include "Libs/Diag/bundle/environment_snapshot.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QOperatingSystemVersion>
#include <QSysInfo>
#include <QThread>
#include <QTimeZone>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

#ifdef Q_OS_WIN
qint64 totalMemoryMb() {
	MEMORYSTATUSEX status{};
	status.dwLength = sizeof(status);
	if (!GlobalMemoryStatusEx(&status)) {
		return 0;
	}
	return static_cast<qint64>(status.ullTotalPhys / (1024 * 1024));
}

qint64 availableMemoryMb() {
	MEMORYSTATUSEX status{};
	status.dwLength = sizeof(status);
	if (!GlobalMemoryStatusEx(&status)) {
		return 0;
	}
	return static_cast<qint64>(status.ullAvailPhys / (1024 * 1024));
}
#endif

} // namespace

QJsonObject EnvironmentSnapshot::collect() {
	QJsonObject info;

	if (const auto* application = QCoreApplication::instance()) {
		info.insert(QStringLiteral("application"), application->applicationName());
		info.insert(QStringLiteral("version"), application->applicationVersion());
		info.insert(QStringLiteral("organization"), application->organizationName());
		info.insert(QStringLiteral("pid"),
			static_cast<qint64>(application->applicationPid()));
	}

	info.insert(QStringLiteral("qt.build"), QStringLiteral(QT_VERSION_STR));
	info.insert(QStringLiteral("qt.runtime"), QString::fromLatin1(qVersion()));
	info.insert(QStringLiteral("os"),
		QSysInfo::prettyProductName());
	info.insert(QStringLiteral("os.version"),
		QOperatingSystemVersion::current().name());
	info.insert(QStringLiteral("os.kernel"),
		QSysInfo::kernelType() + QLatin1Char(' ') + QSysInfo::kernelVersion());
	info.insert(QStringLiteral("cpu.architecture"),
		QSysInfo::currentCpuArchitecture());
	info.insert(QStringLiteral("cpu.buildArchitecture"),
		QSysInfo::buildCpuArchitecture());
	info.insert(QStringLiteral("cpu.threads"),
		QThread::idealThreadCount());
	info.insert(QStringLiteral("locale"), QLocale::system().name());
	info.insert(QStringLiteral("timezone"),
		QString::fromUtf8(QTimeZone::systemTimeZoneId()));
	info.insert(QStringLiteral("utcOffsetSeconds"),
		QDateTime::currentDateTime().offsetFromUtc());

#ifdef Q_OS_WIN
	info.insert(QStringLiteral("memory.totalMb"), totalMemoryMb());
	info.insert(QStringLiteral("memory.availableMb"), availableMemoryMb());
#endif

	return info;
}
