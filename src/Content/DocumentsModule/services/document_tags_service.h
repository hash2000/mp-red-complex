#pragma once
#include "Libs/EngineAbstractions/scripting/documents/i_document_tags.h"

#include <QObject>

class DatabasesService;
class SQLiteConnection;

/// Теги классов документов в базе `documents`.
///
/// Таблица `document_tags` хранит пары «полное имя класса — тег». Сервис не
/// кеширует значения: теги читаются при открытии диалога и после правки
/// сразу становятся видны остальным.
class DocumentTagsService : public QObject, public IDocumentTags {
	Q_OBJECT
public:
	explicit DocumentTagsService(DatabasesService* databases, QObject* parent = nullptr);
	~DocumentTagsService() override;

	QStringList availableTags() const override;
	QStringList tagsForClass(const QString& className) const override;
	bool setTagsForClass(const QString& className, const QStringList& tags,
		QString* error = nullptr) override;
	QStringList classesWithTag(const QString& tag) const override;
	QString lastError() const override;

private:
	SQLiteConnection* connection() const;
	void setError(const QString& message);

	DatabasesService* _databases = nullptr;
	mutable QString _errorText;
};
