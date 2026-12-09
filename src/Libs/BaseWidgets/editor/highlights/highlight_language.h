#pragma once
#include "Libs/BaseWidgets/editor/languages/language_info.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

class IHighlightHandler;
class SimpleHighlightRules;

/// Язык подсветки: описание, база простых правил и обработчик.
///
/// Объекты языков принадлежат LanguageService. Указатель на язык остаётся
/// действительным при перезагрузке конфигурации: сервис обновляет поля
/// существующего объекта и не создаёт новый вместо него.
struct HighlightLanguage {
	/// Язык в том числе описывает, как его найти: расширения и mime-типы.
	LanguageInfo info;
	/// Идентификатор обработчика: `simple`, `markdown` или `html`.
	QString handlerId = QStringLiteral("simple");
	/// База простых правил (может быть пустой).
	std::shared_ptr<SimpleHighlightRules> rules;
	/// Обработчик строки: простой или встроенный сложный.
	std::shared_ptr<IHighlightHandler> handler;

	const QString& id() const {
		return info.id;
	}
};

/// Описание правила для редактора пользовательских вариантов подсветки.
struct HighlightRuleSpec {
	/// `pattern` или `block`.
	QString kind = QStringLiteral("pattern");
	QString pattern;
	QString start;
	QString end;
	/// Имя группы стилей из темы.
	QString style;
	QStringList options;
	int priority = 0;
	/// Участвует ли правило в поиске сворачиваемых блоков.
	bool fold = false;
};

/// Описание языка для редактора пользовательских вариантов подсветки.
struct HighlightLanguageSpec {
	QString id;
	QString name;
	QString mimeType;
	QStringList extensions;
	QString icon;
	/// `simple`, `markdown` или `html`.
	QString handler = QStringLiteral("simple");
	/// Режим поиска блоков: `none`, `rules`, `indent`, `brackets`, `xml`,
	/// `fences` или комбинация через `+`.
	QString foldMode = QStringLiteral("rules");
	QList<HighlightRuleSpec> rules;
};
