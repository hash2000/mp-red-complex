#pragma once
#include "Libs/Engine/scripting/parser/markdown/markdown_blocks.h"

#include <QString>

/// Разбор markdown в блоки содержимого.
///
/// Поддерживаются: заголовки `#`..`######`, ограждения кода ```lang,
/// таблицы с `|`, картинки `![alt](src)`, списки `-`, `*`, `+` и `1.` с
/// вложенностью по отступу, чек-листы `- [ ]`/`- [x]`, внутристрочные
/// `**жирный**`, `*курсив*`, `_курсив_`, `~~зачёркнутый~~`,
/// `<u>подчёркнутый</u>`, `{color:#RRGGBB}цвет{/color}`, `` `код` `` и
/// стикеры `:sticker:имя:`.
///
/// Парсер общий и стоит в движке вместе с остальными парсерами, а не в UI:
/// тот же текст разбирается для ленты, заметок и экспорта. Сериализация
/// карточек ленты в формате markdown живёт в `Libs/Feed` (`MarkdownCardFormat`).
namespace Markdown {

/// Разобрать markdown в блоки.
BlockList parse(const QString& text);

/// Разобрать одну строку во фрагменты (жирный, курсив и прочее).
QVector<TextRun> parseInline(const QString& text);

/// Простой текст блоков без разметки: для поиска и копирования.
QString toPlainText(const BlockList& blocks);

/// Собрать блоки обратно в markdown: заголовки, начертания, цвет, код,
/// таблицы, картинки и списки. Действие, обратное `parse()`: разметка
/// сохраняется, поэтому результат годится и для буфера обмена, и для файла.
QString toMarkdown(const BlockList& blocks);

} // namespace Markdown
