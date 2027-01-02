#pragma once
#include "Libs/EngineAbstractions/scripting/documents/i_document_sessions.h"

#include <QObject>

class DatabasesService;
class SQLiteConnection;

/// Хранилище сессий документов в базе `documents`.
///
/// Таблица `document_sessions` заменяется целиком при сохранении: в ней
/// ровно тот набор документов, который был открыт на момент завершения
/// приложения. Значения переменных хранятся компактным JSON.
class DocumentSessionsService : public QObject, public IDocumentSessions {
	Q_OBJECT
public:
	explicit DocumentSessionsService(DatabasesService* databases,
		QObject* parent = nullptr);
	~DocumentSessionsService() override;

	bool saveSessions(const QList<DocumentSession>& sessions,
		QString* error = nullptr) override;
	QList<DocumentSession> loadSessions(QString* error = nullptr) override;
	bool clearSessions(QString* error = nullptr) override;
	QString lastError() const override;

private:
	SQLiteConnection* connection() const;
	void setError(const QString& message);

	DatabasesService* _databases = nullptr;
	mutable QString _errorText;
};
