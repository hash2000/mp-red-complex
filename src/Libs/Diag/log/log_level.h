#pragma once
#include <QString>
#include <QStringView>
#include <QtGlobal>

#include <optional>

/// Уровень записи журнала. Порядок сравнения важен:
/// Debug < Info < Warning < Critical < Fatal.
enum class LogLevel {
	Debug = 0,
	Info = 1,
	Warning = 2,
	Critical = 3,
	Fatal = 4,
};

/// Имя уровня для журнала и манифеста: "debug", "info", "warning", ...
QString logLevelName(LogLevel level);

/// Разбор имени уровня без учёта регистра; неизвестное имя — nullopt.
std::optional<LogLevel> logLevelFromName(QStringView name);

/// Уровень, соответствующий типу сообщения Qt (QtWarningMsg и т.д.).
LogLevel logLevelFromMessageType(QtMsgType type);
