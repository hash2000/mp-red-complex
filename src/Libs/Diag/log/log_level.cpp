#include "Libs/Diag/log/log_level.h"

QString logLevelName(LogLevel level) {
	switch (level) {
	case LogLevel::Debug:
		return QStringLiteral("debug");
	case LogLevel::Info:
		return QStringLiteral("info");
	case LogLevel::Warning:
		return QStringLiteral("warning");
	case LogLevel::Critical:
		return QStringLiteral("critical");
	case LogLevel::Fatal:
		return QStringLiteral("fatal");
	}

	return QStringLiteral("unknown");
}

std::optional<LogLevel> logLevelFromName(QStringView name) {
	const auto normalized = name.toString().trimmed().toLower();
	if (normalized.isEmpty()) {
		return std::nullopt;
	}

	if (normalized == QStringLiteral("debug")) {
		return LogLevel::Debug;
	}
	if (normalized == QStringLiteral("info")) {
		return LogLevel::Info;
	}
	if (normalized == QStringLiteral("warning")) {
		return LogLevel::Warning;
	}
	if (normalized == QStringLiteral("critical")) {
		return LogLevel::Critical;
	}
	if (normalized == QStringLiteral("fatal")) {
		return LogLevel::Fatal;
	}

	return std::nullopt;
}

LogLevel logLevelFromMessageType(QtMsgType type) {
	switch (type) {
	case QtDebugMsg:
		return LogLevel::Debug;
	case QtInfoMsg:
		return LogLevel::Info;
	case QtWarningMsg:
		return LogLevel::Warning;
	case QtCriticalMsg:
		return LogLevel::Critical;
	case QtFatalMsg:
		return LogLevel::Fatal;
	}

	return LogLevel::Info;
}
