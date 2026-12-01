#pragma once
#include "Libs/BaseWidgets/editor/languages/i_language_definition_provider.h"

class DatabasesService;

/// Языки подсветки в базе `highlighting`.
///
/// Таблицы описаны в `Configurations/database_types/highlighting.yaml`:
/// `languages` (id, name, mime, icon, extensions) и `rules` (language_id,
/// pattern, end_pattern, style, priority). Если `end_pattern` пуст, правило
/// считается обычным регулярным выражением, иначе — началом/концом
/// многострочного участка.
///
/// В схеме нет отдельного признака обработчика: сложные обработчики
/// встроенные, поэтому `markdown` и `html` определяются по идентификатору
/// языка, остальные языки используют простые правила.
class LanguageDbProvider final : public ILanguageDefinitionProvider {
public:
	explicit LanguageDbProvider(DatabasesService* databases);
	~LanguageDbProvider() override;

	bool isAvailable() const override;
	bool loadLanguages(QList<HighlightLanguageSpec>& languages, QString* error) override;
	bool saveLanguage(const HighlightLanguageSpec& language, QString* error) override;
	bool removeLanguage(const QString& id, QString* error) override;

	/// Имя типа базы данных подсветки.
	static QString databaseType();

	/// Обработчик, который получает язык по его идентификатору.
	static QString handlerForLanguage(const QString& id);

private:
	class Private;
	std::unique_ptr<Private> d;
};
