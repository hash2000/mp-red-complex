#include "Libs/Diag/log/log_ring_buffer_sink.h"

#include <QMutexLocker>

LogRingBufferSink::LogRingBufferSink(int capacity)
	: buffer(capacity > 0 ? capacity : 1) {
}

void LogRingBufferSink::write(const LogRecord& record) {
	QMutexLocker locker(&mutex);
	buffer.push(record);
}

QVector<LogRecord> LogRingBufferSink::records() const {
	QMutexLocker locker(&mutex);
	return buffer.toVector();
}

void LogRingBufferSink::clear() {
	QMutexLocker locker(&mutex);
	buffer.clear();
}

int LogRingBufferSink::size() const {
	QMutexLocker locker(&mutex);
	return buffer.size();
}

int LogRingBufferSink::capacity() const {
	QMutexLocker locker(&mutex);
	return buffer.capacity();
}
