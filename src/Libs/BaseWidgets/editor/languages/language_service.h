#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"

#include <QList>
#include <QString>
#include <memory>
#include <optional>

class HighlightTheme;
class ILanguageDefinitionProvider;
class Resources;
class IHighlightHandler;

/// Сервис языков подсветки и форматирования.
///
/// Единственное место, которое знает, как язык связан с файлом:
/// расширение или mime-тип → язык. Источник правил подключается снаружи
/// (`ILanguageDefinitionProvider`): в приложении это база данных `highlighting`,
/// а при её отсутствии — файлы `highlighting/languages` и `highlighting/users`
/// из конфигурации. Стили — всегда из темы (`highlighting.yaml`). Поэтому
/// подсветка, форматирование и другие алгоритмы получают одно и то же
/// описание языка, а не каждый свою таблицу.
class LanguageService {
public:
	explicit LanguageService(Resources* resources);
	~LanguageService();

	/// Подключить хранилище правил. nullptr — вернуться к файлам YAML.
	/// Сервис забирает владение и сразу перечитывает языки.
	void setDefinitionProvider(std::unique_ptr<ILanguageDefinitionProvider> provider);

	/// true — правила читаются из подключённого хранилища (базы данных),
	/// false — из файлов конфигурации.
	bool usesDefinitionProvider() const;

	/// Перечитать стили темы и правила языков. Указатели на уже выданные
	/// языки остаются действительными.
	bool reload();

	const HighlightTheme& theme() const;

	/// Язык по идентификатору. Понимает также расширение без точки и mime-тип.
	const HighlightLanguage* language(const QString& idOrExtensionOrMime) const;
	const HighlightLanguage* languageForFile(const QString& path) const;
	const HighlightLanguage* languageForMimeType(const QString& mimeType) const;
	const HighlightLanguage* languageForExtension(const QString& extension) const;
	QList<const HighlightLanguage*> languages() const;

	/// Обработчик языка; nullptr — языка нет.
	const IHighlightHandler* handler(const QString& languageId) const;

	/// Каталог встроенных правил и каталог пользовательских вариантов.
	QString languagesDirectory() const;
	QString userLanguagesDirectory() const;

	/// Описание языка для редактора: правила в исходном виде.
	std::optional<HighlightLanguageSpec> languageSpec(const QString& id) const;
	/// true — язык (или его переопределение) лежит в пользовательском каталоге.
	bool isUserLanguage(const QString& id) const;

	/// Записать пользовательский вариант языка и перечитать правила.
	bool saveUserLanguage(const HighlightLanguageSpec& spec, QString* error = nullptr);
	/// Удалить пользовательский вариант языка.
	bool removeUserLanguage(const QString& id, QString* error = nullptr);

private:
	class Private;
	std::unique_ptr<Private> d;
};
