#pragma once
#include <QByteArray>
#include <QColor>
#include <QString>
#include <QStringList>
#include <QVector>

#include <variant>

/// Содержимое документа markdown в виде блоков.
///
/// Модель не знает о виджетах: блок описывает содержимое (текст, таблицу,
/// картинку, список, код), а виджеты ленты (`Libs/Feed`) превращают его в
/// подходящий Qt-виджет в режиме только чтения. Разбор выполняет
/// `Markdown::parse()`, поэтому один и тот же текст одинаково рисуется
/// в чате, заметках и любом другом списке.
namespace Markdown {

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
	/// Цвет фрагмента. Невалидный — цвет темы: разметка задаёт цвет только
	/// там, где он важен (`{color:#RRGGBB}…{/color}`).
	QColor color;
	/// Непусто — фрагмент является элементом стикер-пака: `text` хранит
	/// подпись, а картинку отдаёт поставщик контекста отрисовки.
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

/// Картинка. `source` — путь к файлу или идентификатор медиа (`media:<sha256>`);
/// `data` — готовое содержимое, если оно уже известно.
struct ImageBlock {
	QString source;
	QString alt;
	QByteArray data;
	/// gif: картинка проигрывается, а не показывается кадром.
	bool animated = false;
};

/// Видео. `source` — идентификатор медиа (`media:<sha256>`) или путь/URL;
/// `mime` — mime-тип, если известен; `data` — уже полученные байты.
/// Разметка: `!video[подпись](источник)` на отдельной строке.
struct VideoBlock {
	QString source;
	QString alt;
	QByteArray data;
	QString mime;
};

/// Произвольный файл-вложение: карточка с именем и открытием по запросу.
/// Разметка: `!file[имя файла](источник)` на отдельной строке.
struct FileBlock {
	QString name;
	QString source;
};

/// Стикер отдельным блоком: строка markdown, состоящая только из токена
/// `:имя:` или `:пак/имя:`. Рисуется как полноразмерный стикер сообщения,
/// а не иконка внутри строки текста.
struct StickerBlock {
	/// Ключ для поставщика стикеров (`пак/имя` или `имя`).
	QString stickerId;
	QString name;
	QString packName;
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
	VideoBlock, FileBlock, StickerBlock, ListBlock>;

struct Block {
	Content content;

	bool isText() const {
		return std::holds_alternative<TextBlock>(content);
	}
};

using BlockList = QVector<Block>;

} // namespace Markdown
