#pragma once
#include <QJsonObject>
#include <QString>

/// Реплика состояния доски: полный JSON документа с LWW по ревизии и автору.
///
/// Это транспортный слой для обмена снимком между участниками сервиса;
/// модель `Board` остаётся локальной и применяет полученный JSON сама.
class BoardReplica {
public:
	QJsonObject state() const;
	quint64 revision() const;
	QString author() const;
	bool isEmpty() const;

	bool applyLocal(const QJsonObject& state, quint64 revision,
		const QString& author);
	bool applyRemote(const QJsonObject& state, quint64 revision,
		const QString& author);

private:
	QJsonObject value;
	quint64 revisionValue = 0;
	QString authorValue;
};
