#pragma once
#include "Libs/Diag/log/log_record.h"

/// Приёмник записей журнала. Реализация обязана быть потокобезопасной:
/// записи приходят из любых потоков приложения.
class ILogSink {
public:
	ILogSink() = default;
	ILogSink(const ILogSink&) = delete;
	ILogSink& operator=(const ILogSink&) = delete;
	virtual ~ILogSink() = default;

	virtual void write(const LogRecord& record) = 0;
	virtual void flush() { }
};
