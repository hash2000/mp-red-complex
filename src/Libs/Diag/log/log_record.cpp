#include "Libs/Diag/log/log_record.h"

#include <QJsonDocument>
#include <QThread>

QJsonObject logRecordToJson(const LogRecord& record) {
	QJsonObject object;
	object.insert(QStringLiteral("ts"), record.timestamp.toUTC().toString(Qt::ISODateWithMs));
	object.insert(QStringLiteral("seq"), record.sequence);
	object.insert(QStringLiteral("level"), logLevelName(record.level));
	object.insert(QStringLiteral("thread"), QString::number(record.threadId));

	if (!record.category.isEmpty()) {
		object.insert(QStringLiteral("category"), record.category);
	}

	if (!record.file.isEmpty()) {
		object.insert(QStringLiteral("file"), record.file);
		object.insert(QStringLiteral("line"), record.line);
	}

	object.insert(QStringLiteral("message"), record.message);
	return object;
}

QByteArray logRecordToJsonLine(const LogRecord& record) {
	return QJsonDocument(logRecordToJson(record)).toJson(QJsonDocument::Compact);
}

quint64 currentThreadId() {
	return static_cast<quint64>(reinterpret_cast<quintptr>(QThread::currentThreadId()));
}
