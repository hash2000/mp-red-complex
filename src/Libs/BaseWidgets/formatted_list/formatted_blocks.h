#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

#include <variant>

/// Блоки форматированного списка.
///
/// Модель не знает о виджетах: блок описывает содержимое (текст, таблицу,
/// картинку, список, код), а `formatted_block_widgets.cpp` превращает его в
/// подходящий Qt-виджет в режиме только чтения. Разбор markdown выполняет
/// `parseMarkdown()`, поэтому один и тот же текст одинаково рисуется в чате,
/// заметках и любом другом списке.
namespace FormattedBlocks {

/// Начертания и украшения фрагмента строки. Битовая маска: у фрагмента
/// может быть сразу несколько признаков.
enum TextStyle : int {
	TextNormal = 0,
	TextBold = 1 << 0,
	TextItalic = 1 << 1,
	TextStrikeOut = 1 << 2,
	TextUnderline = 1 << 3,
	TextCode = 1 << 4,
};

/// Фрагмент строки с одинаковым оформлением.
struct TextRun {
	QString text;
	int style = TextNormal;
	/// Непусто — фрагмент является элементом стикер-пака: `text` хранит
	/// подпись, а картинку отдаёт `StickerResolver` контекста отрисовки.
	QString stickerId;
};

/// Абзац: одна экранная строка исходного текста.
struct Paragraph {
	QVector<TextRun> runs;
};

/// Блок текста. `headingLevel` 0 — обычный текст, 1..6 — заголовки h1..h6.
struct TextBlock {
	QVector<Paragraph> paragraphs;
	int headingLevel = 0;
};

/// Блок кода с языком подсветки из ограждения (```lang).
struct CodeBlock {
	QString language;
	QString text;
};

/// Таблица: первая строка — заголовок.
struct TableBlock {
	QStringList headers;
	QVector<QStringList> rows;
};

/// Картинка. `source` — путь к файлу или идентификатор медиа; `data` —
/// готовое содержимое, если оно уже известно.
struct ImageBlock {
	QString source;
	QString alt;
	QByteArray data;
	/// gif: картинка проигрывается, а не показывается кадром.
	bool animated = false;
};

/// Строка списка: нумерованного, маркированного или чек-листа.
struct ListEntry {
	/// Уровень вложенности: 0 — верхний, дальше вложенные списки.
	int level = 0;
	QVector<TextRun> runs;
	bool ordered = false;
	/// Номер в нумерованном списке (с единицы).
	int number = 0;
	bool checkable = false;
	bool checked = false;
};

/// Блок списка: все строки одного списка, включая вложенные.
struct ListBlock {
	QVector<ListEntry> entries;
};

using Content = std::variant<TextBlock, CodeBlock, TableBlock, ImageBlock,
	ListBlock>;

struct Block {
	Content content;

	bool isText() const {
		return std::holds_alternative<TextBlock>(content);
	}
};

using BlockList = QVector<Block>;

/// Разобрать markdown в блоки.
///
/// Поддерживаются: заголовки `#`..`######`, ограждения кода ```lang,
/// таблицы с `|`, картинки `![alt](src)`, списки `-`, `*`, `+` и `1.` с
/// вложенностью по отступу, чек-листы `- [ ]`/`- [x]`, внутристрочные
/// `**жирный**`, `*курсив*`, `_курсив_`, `~~зачёркнутый~~`, `<u>подчёркнутый</u>`,
/// `` `код` `` и стикеры `:sticker:имя:`.
BlockList parseMarkdown(const QString& text);

/// Разобрать одну строку во фрагменты (жирный, курсив и прочее).
QVector<TextRun> parseInline(const QString& text);

/// Простой текст блоков без разметки: для поиска и копирования.
QString toPlainText(const BlockList& blocks);

} // namespace FormattedBlocks
