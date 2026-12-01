#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"

#include <QList>
#include <QString>

#include <memory>

/// Хранилище описаний языков подсветки.
///
/// LanguageService читает из него встроенные языки и сохраняет изменения.
/// Реализация может быть файловой (YAML) или базой данных; сервис не знает
/// деталей хранения.
class ILanguageDefinitionProvider {
public:
	virtual ~ILanguageDefinitionProvider() = default;

	/// Хранилище доступно и готово отдавать правила.
	virtual bool isAvailable() const = 0;

	/// Прочитать все языки. false — ошибка (текст в error).
	virtual bool loadLanguages(QList<HighlightLanguageSpec>& languages,
		QString* error) = 0;

	/// Добавить или обновить язык вместе с его правилами.
	virtual bool saveLanguage(const HighlightLanguageSpec& language, QString* error) = 0;

	/// Удалить язык и его правила.
	virtual bool removeLanguage(const QString& id, QString* error) = 0;
};
