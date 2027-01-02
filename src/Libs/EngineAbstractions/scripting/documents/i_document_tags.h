#pragma once
#include <QString>
#include <QStringList>

/// Теги классов документов.
///
/// Тег — произвольное короткое имя (например, `buffer-editor`), сопоставленное
/// полному имени класса документа. Теги хранятся в базе `documents`, поэтому
/// их можно менять без пересборки приложения. Диалог создания документа
/// фильтрует список типов по тегам, а команды находят документы, умеющие
/// работать с буфером данных.
class IDocumentTags {
public:
	IDocumentTags() = default;
	virtual ~IDocumentTags() = default;

	/// Все известные теги (по алфавиту).
	virtual QStringList availableTags() const = 0;

	/// Теги класса документа; пустой список — тегов нет.
	virtual QStringList tagsForClass(const QString& className) const = 0;

	/// Заменить набор тегов класса. false — база недоступна или запись
	/// отклонена (причина в lastError()).
	virtual bool setTagsForClass(const QString& className, const QStringList& tags,
		QString* error = nullptr) = 0;

	/// Полные имена классов, у которых есть указанный тег.
	virtual QStringList classesWithTag(const QString& tag) const = 0;

	/// Последняя ошибка (диагностика и сообщения команды).
	virtual QString lastError() const = 0;
};
