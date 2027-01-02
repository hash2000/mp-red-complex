#pragma once
#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown_blocks.h"

#include <QString>

namespace Feed {

/// Абстрактный формат получения данных из карточки ленты и разбора внешнего
/// текста в её содержимое.
///
/// Так же, как `IFeedStorage` изолирует библиотеку от источника истории на
/// входе, `IFeedCardFormat` изолирует виджеты от синтаксиса данных на выходе:
/// таблица, список, код и текст отдают формату своё содержимое и диапазон
/// выделения, а он превращает их в строку нужного формата. Поэтому библиотека
/// не знает, в каком виде данные уйдут наружу (markdown, простой текст или
/// формат конкретного документа).
///
/// Экземпляр передаётся снаружи через `BlockContext::format`; указатель должен
/// жить дольше виджетов ленты. В библиотеке нет формата по умолчанию: без
/// формата (`nullptr`) карточка и блоки отдают простой текст без разметки.
/// Чат подставляет свой `MarkdownCardFormat` сам.
class IFeedCardFormat {
public:
	virtual ~IFeedCardFormat() = default;

	/// Имя формата для выбора потребителем ("markdown" и т.п.).
	virtual QString name() const = 0;

	/// MIME-тип результата при передаче наружу (буфер обмена, экспорт).
	virtual QString mimeType() const;

	/// Разобрать внешний текст в блоки содержимого карточки.
	virtual Markdown::BlockList parseBlocks(const QString& text) const = 0;

	/// Собрать все блоки карточки в текст формата (без шапки карточки).
	virtual QString serializeBlocks(const Markdown::BlockList& blocks) const = 0;

	/// Сериализовать кусок простого текста абзаца (без блочной разметки).
	/// Реализация по умолчанию возвращает текст без изменений.
	virtual QString serializeText(const QString& plainText) const;

	/// Сериализовать строки таблицы от `firstRow` до `lastRow` включительно.
	/// Нумерация совпадает с выделяемым текстом таблицы: строка 0 — шапка,
	/// дальше строки данных. Пустой или неверный диапазон даёт пустую строку.
	virtual QString serializeTableRange(const Markdown::TableBlock& table,
		int firstRow, int lastRow) const = 0;

	/// Сериализовать пункты списка от `firstIndex` до `lastIndex` включительно
	/// (индексы в `ListBlock::entries`).
	virtual QString serializeListRange(const Markdown::ListBlock& list,
		int firstIndex, int lastIndex) const = 0;

	/// Сериализовать диапазон `[from, to)` символов текста кода `code.text`.
	virtual QString serializeCodeRange(const Markdown::CodeBlock& code,
		int from, int to) const = 0;
};

} // namespace Feed
