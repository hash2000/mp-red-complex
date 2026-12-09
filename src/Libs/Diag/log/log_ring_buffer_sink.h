#pragma once
#include "Libs/Diag/log/i_log_sink.h"
#include "Libs/Diag/util/circular_buffer.h"

#include <QMutex>
#include <QVector>

/// Приёмник в память: последние записи журнала. Нужен, чтобы приложить
/// хвост журнала к отчёту о проблеме, даже если файловый приёмник не включён.
class LogRingBufferSink final : public ILogSink {
public:
	explicit LogRingBufferSink(int capacity = 4096);

	void write(const LogRecord& record) override;

	QVector<LogRecord> records() const;
	void clear();
	int size() const;
	int capacity() const;

private:
	mutable QMutex mutex;
	CircularBuffer<LogRecord> buffer;
};
