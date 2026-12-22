#pragma once
#include "Libs/Diag/log/log_level.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QMetaType>
#include <QString>
#include <QtGlobal>

/// Одна запись журнала. Время хранится в UTC, поток — числовой
/// идентификатор, чтобы запись можно было безопасно отправить из любого потока.
struct LogRecord {
	qint64 sequence = 0;
	QDateTime timestamp;
	LogLevel level = LogLevel::Info;
	QString category;
	QString message;
	QString file;
	int line = 0;
	quint64 threadId = 0;
};

/// Запись в виде JSON-объекта: ключи ts, seq, level, category, thread,
/// file, line, message. Пустые поля опускаются.
QJsonObject logRecordToJson(const LogRecord& record);

/// Компактная JSON-строка для построчного журнала (без перевода строки).
QByteArray logRecordToJsonLine(const LogRecord& record);

/// Идентификатор текущего потока в виде числа.
quint64 currentThreadId();

Q_DECLARE_METATYPE(LogRecord)
