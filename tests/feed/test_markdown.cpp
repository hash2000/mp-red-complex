#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown.h"
#include "Libs/Feed/formats/markdown/markdown_card_format.h"

#include <QTest>

using namespace Markdown;

namespace {

/// Собрать текст блоков в одну строку — так проверки читаются компактнее.
QString textOf(const BlockList& blocks) {
	return toPlainText(blocks);
}

/// Первый блок указанного вида или пустой указатель.
template <typename T>
const T* firstAs(const BlockList& blocks) {
	for (const auto& block : blocks) {
		if (const auto* value = std::get_if<T>(&block.content)) {
			return value;
		}
	}
	return nullptr;
}

QString styleText(const QVector<TextRun>& runs) {
	QString result;
	for (const auto& run : runs) {
		result += run.text;
	}
	return result;
}

} // namespace

class TestMarkdown : public QObject {
	Q_OBJECT

private slots:
	void plainParagraph();
	void headingLevels();
	void paragraphsSplitByBlankLine();
	void inlineBoldItalicStrike();
	void inlineUnderline();
	void inlineCode();
	void inlineColor();
	void inlineSticker();
	void inlinEscape();
	void fencedCode();
	void table();
	void imageAndGif();
	void videoBlock();
	void fileBlock();
	void packStickerToken();
	void stickerBlockLine();
	void unorderedList();
	void orderedList();
	void nestedList();
	void checklist();
	void mixedDocument();
	void plainTextOfDocument();
	void markdownCardFormatBlocks();
	void markdownCardFormatTableRange();
	void markdownCardFormatListRange();
	void markdownCardFormatCodeRange();
};

void TestMarkdown::plainParagraph() {
	// Given: одна строка без разметки.
	const auto blocks = parse(QStringLiteral("просто текст"));

	// Then: один текстовый блок, уровень заголовка нулевой.
	QCOMPARE(blocks.size(), 1);
	const auto* text = firstAs<TextBlock>(blocks);
	QVERIFY(text);
	QCOMPARE(text->headingLevel, 0);
	QCOMPARE(text->paragraphs.size(), 1);
	QCOMPARE(styleText(text->paragraphs.first().runs),
		QStringLiteral("просто текст"));
}

void TestMarkdown::headingLevels() {
	// Given: заголовки разного уровня.
	const auto blocks = parse(QStringLiteral("# один\n\n### три\n\n###### шесть"));

	// Then: уровни перенесены в блок, символы `#` не попали в текст.
	QCOMPARE(blocks.size(), 3);
	QCOMPARE(std::get<TextBlock>(blocks.at(0).content).headingLevel, 1);
	QCOMPARE(std::get<TextBlock>(blocks.at(1).content).headingLevel, 3);
	QCOMPARE(std::get<TextBlock>(blocks.at(2).content).headingLevel, 6);
	QCOMPARE(textOf(blocks), QStringLiteral("один\nтри\nшесть"));
}

void TestMarkdown::paragraphsSplitByBlankLine() {
	// Given: две строки подряд и две строки через пустую.
	const auto joined = parse(QStringLiteral("первый\nвторой"));
	const auto split = parse(QStringLiteral("первый\n\nвторой"));

	// Then: перенос строки остаётся абзацем внутри блока, а пустая строка
	// заканчивает блок: между абзацами разметки и между блоками разный
	// отступ при отрисовке.
	QCOMPARE(joined.size(), 1);
	QCOMPARE(std::get<TextBlock>(joined.first().content).paragraphs.size(), 2);
	QCOMPARE(split.size(), 2);
	QCOMPARE(std::get<TextBlock>(split.at(0).content).paragraphs.size(), 1);
	QCOMPARE(textOf(split), QStringLiteral("первый\nвторой"));
}

void TestMarkdown::inlineBoldItalicStrike() {
	// Given: начертания тремя видами маркеров.
	const auto runs = parseInline(
		QStringLiteral("a **b** *c* ~~d~~ _e_"));

	// Then: жирный, курсив и зачёркнутый распознаны, текст очищен от маркеров.
	bool bold = false;
	bool italic = false;
	bool strike = false;
	for (const auto& run : runs) {
		if (run.text == QLatin1String("b")) {
			bold = run.style & TextBold;
		}
		if (run.text == QLatin1String("c") || run.text == QLatin1String("e")) {
			italic = italic || (run.style & TextItalic);
		}
		if (run.text == QLatin1String("d")) {
			strike = run.style & TextStrikeOut;
		}
	}
	QVERIFY(bold);
	QVERIFY(italic);
	QVERIFY(strike);
	QCOMPARE(styleText(runs), QStringLiteral("a b c d e"));
}

void TestMarkdown::inlineUnderline() {
	// Given: подчёркнутый фрагмент тегом.
	const auto runs = parseInline(QStringLiteral("<u>под</u>чёркнутый"));

	// Then: признак подчёркивания стоит только на фрагменте.
	QCOMPARE(runs.size(), 2);
	QVERIFY(runs.first().style & TextUnderline);
	QVERIFY(!(runs.last().style & TextUnderline));
	QCOMPARE(runs.first().text, QStringLiteral("под"));
}

void TestMarkdown::inlineCode() {
	// Given: фрагмент в обратных кавычках.
	const auto runs = parseInline(QStringLiteral("вызов `parse()` тут"));

	// Then: код распознан, кавычки убраны.
	bool found = false;
	for (const auto& run : runs) {
		if (run.text == QLatin1String("parse()")) {
			found = true;
			QVERIFY(run.style & TextCode);
		}
	}
	QVERIFY(found);
}

void TestMarkdown::inlineColor() {
	// Given: цветной фрагмент.
	const auto runs = parseInline(
		QStringLiteral("{color:#FF0000}красный{/color} обычный"));

	// Then: цвет применился к фрагменту и не перетёк на следующий.
	QCOMPARE(runs.first().text, QStringLiteral("красный"));
	QCOMPARE(runs.first().color, QColor(0xFF, 0x00, 0x00));
	QCOMPARE(runs.last().text, QStringLiteral(" обычный"));
	QVERIFY(!runs.last().color.isValid());
}

void TestMarkdown::inlineSticker() {
	// Given: стикер в тексте.
	const auto runs = parseInline(QStringLiteral("привет :cat_smile: пока"));

	// Then: стикер — отдельный фрагмент с идентификатором.
	bool found = false;
	for (const auto& run : runs) {
		if (!run.stickerId.isEmpty()) {
			found = true;
			QCOMPARE(run.stickerId, QStringLiteral("cat_smile"));
		}
	}
	QVERIFY(found);
}

void TestMarkdown::inlinEscape() {
	// Given: экранированный маркер.
	const auto runs = parseInline(QStringLiteral("не \\*курсив\\*"));

	// Then: звёздочки остались текстом, начертание не включилось.
	QCOMPARE(styleText(runs), QStringLiteral("не *курсив*"));
	for (const auto& run : runs) {
		QVERIFY(!(run.style & TextItalic));
	}
}

void TestMarkdown::fencedCode() {
	// Given: блок кода с языком.
	const auto blocks = parse(QStringLiteral(
		"```cpp\nint main() {\n  return 0;\n}\n```"));

	// Then: блок кода с языком и текстом без ограждения.
	const auto* code = firstAs<CodeBlock>(blocks);
	QVERIFY(code);
	QCOMPARE(code->language, QStringLiteral("cpp"));
	QCOMPARE(code->text, QStringLiteral("int main() {\n  return 0;\n}"));
}

void TestMarkdown::table() {
	// Given: таблица с заголовком и двумя строками.
	const auto blocks = parse(QStringLiteral(
		"| имя | роль |\n|---|---|\n| a | b |\n| c | d |"));

	// Then: заголовок и строки разделены.
	const auto* table = firstAs<TableBlock>(blocks);
	QVERIFY(table);
	QCOMPARE(table->headers, QStringList({ QStringLiteral("имя"),
		QStringLiteral("роль") }));
	QCOMPARE(table->rows.size(), 2);
	QCOMPARE(table->rows.at(1).at(0), QStringLiteral("c"));
}

void TestMarkdown::imageAndGif() {
	// Given: картинка и gif.
	const auto blocks = parse(QStringLiteral(
		"![кошка](cat.png)\n\n![анимация](dog.gif)"));

	// Then: gif помечен как анимированный, путь сохранён.
	const auto* image = firstAs<ImageBlock>(blocks);
	QVERIFY(image);
	QCOMPARE(image->alt, QStringLiteral("кошка"));
	QCOMPARE(image->source, QStringLiteral("cat.png"));
	QVERIFY(!image->animated);

	bool animated = false;
	for (const auto& block : blocks) {
		if (const auto* value = std::get_if<ImageBlock>(&block.content)) {
			animated = animated || value->animated;
		}
	}
	QVERIFY(animated);
}

void TestMarkdown::unorderedList() {
	// Given: маркированный список тремя маркерами.
	const auto blocks = parse(QStringLiteral("- один\n* два\n+ три"));

	// Then: все строки попали в один список, номера растут.
	const auto* list = firstAs<ListBlock>(blocks);
	QVERIFY(list);
	QCOMPARE(list->entries.size(), 3);
	for (const auto& entry : list->entries) {
		QVERIFY(!entry.ordered);
	}
	QCOMPARE(styleText(list->entries.at(2).runs), QStringLiteral("три"));
}

void TestMarkdown::orderedList() {
	// Given: нумерованный список.
	const auto blocks = parse(QStringLiteral("1. первый\n2. второй"));

	// Then: номера взяты из разметки.
	const auto* list = firstAs<ListBlock>(blocks);
	QVERIFY(list);
	QCOMPARE(list->entries.size(), 2);
	QVERIFY(list->entries.at(0).ordered);
	QCOMPARE(list->entries.at(1).number, 2);
}

void TestMarkdown::nestedList() {
	// Given: вложенный список с отступом.
	const auto blocks = parse(QStringLiteral(
		"- верх\n  - вложенный\n    - глубже"));

	// Then: уровень вложенности задан отступом.
	const auto* list = firstAs<ListBlock>(blocks);
	QVERIFY(list);
	QCOMPARE(list->entries.size(), 3);
	QCOMPARE(list->entries.at(0).level, 0);
	QCOMPARE(list->entries.at(1).level, 1);
	QCOMPARE(list->entries.at(2).level, 2);
}

void TestMarkdown::checklist() {
	// Given: чек-лист с отмеченным и пустым пунктом.
	const auto blocks = parse(QStringLiteral("- [x] сделано\n- [ ] не сделано"));

	// Then: признаки отмеченности различаются.
	const auto* list = firstAs<ListBlock>(blocks);
	QVERIFY(list);
	QCOMPARE(list->entries.size(), 2);
	QVERIFY(list->entries.at(0).checkable);
	QVERIFY(list->entries.at(0).checked);
	QVERIFY(list->entries.at(1).checkable);
	QVERIFY(!list->entries.at(1).checked);
	QCOMPARE(styleText(list->entries.at(1).runs), QStringLiteral("не сделано"));
}

void TestMarkdown::mixedDocument() {
	// Given: сообщение со всеми видами содержимого.
	const auto blocks = parse(QStringLiteral(
		"## Итоги\n\n"
		"текст со **смыслом**\n\n"
		"- пункт\n"
		"- [ ] задача\n\n"
		"```py\nprint(1)\n```\n\n"
		"| a | b |\n|---|---|\n| 1 | 2 |\n\n"
		"![схема](a.png)\n"));

	// Then: блоки идут в порядке исходника, ничего не потеряно.
	QVERIFY(blocks.size() >= 6);
	QCOMPARE(std::get<TextBlock>(blocks.at(0).content).headingLevel, 2);
	QVERIFY(firstAs<ListBlock>(blocks));
	QVERIFY(firstAs<CodeBlock>(blocks));
	QVERIFY(firstAs<TableBlock>(blocks));
	QVERIFY(firstAs<ImageBlock>(blocks));
}

void TestMarkdown::plainTextOfDocument() {
	// Given: документ с разметкой.
	const auto blocks = parse(QStringLiteral(
		"# Заголовок\n\n**жирный** текст\n\n- пункт\n\n```cpp\ncode\n```"));

	// Then: простой текст содержит содержимое без маркеров разметки.
	const QString plain = textOf(blocks);
	QVERIFY(plain.contains(QStringLiteral("Заголовок")));
	QVERIFY(plain.contains(QStringLiteral("жирный текст")));
	QVERIFY(plain.contains(QStringLiteral("пункт")));
	QVERIFY(plain.contains(QStringLiteral("code")));
	QVERIFY(!plain.contains(QStringLiteral("**")));
	QVERIFY(!plain.contains(QStringLiteral("```")));
}

void TestMarkdown::markdownCardFormatBlocks() {
	const Feed::MarkdownCardFormat format;
	const QString source = QStringLiteral("# Заголовок\n\nтекст **жирный**\n\n| a |\n|---|\n| 1 |");

	const auto blocks = format.parseBlocks(source);
	QCOMPARE(blocks.size(), parse(source).size());
	QCOMPARE(toMarkdown(blocks), toMarkdown(parse(source)));
	QCOMPARE(format.name(), QStringLiteral("markdown"));
	QCOMPARE(format.mimeType(), QStringLiteral("text/markdown"));
	QCOMPARE(format.serializeBlocks(blocks), toMarkdown(parse(source)));
}

void TestMarkdown::markdownCardFormatTableRange() {
	const Feed::MarkdownCardFormat format;
	const auto table = std::get<TableBlock>(parse(
		QStringLiteral("| a | b |\n|---|---|\n| 1 | 2 |\n| 3 | 4 |")).first().content);

	QCOMPARE(format.serializeTableRange(table, 0, 1),
		QStringLiteral("| a | b |\n| --- | --- |\n| 1 | 2 |"));
	QCOMPARE(format.serializeTableRange(table, 2, 2),
		QStringLiteral("| 3 | 4 |"));
	QCOMPARE(format.serializeTableRange(table, -3, 99),
		QStringLiteral("| a | b |\n| --- | --- |\n| 1 | 2 |\n| 3 | 4 |"));
	QCOMPARE(format.serializeTableRange(table, 3, 1), QString());
}

void TestMarkdown::markdownCardFormatListRange() {
	const Feed::MarkdownCardFormat format;
	const auto list = std::get<ListBlock>(parse(
		QStringLiteral("- [x] первый **пункт**\n  - вложенный\n- третий")).first().content);

	QCOMPARE(format.serializeListRange(list, 0, 1),
		QStringLiteral("- [x] первый **пункт**\n  - вложенный"));
	QCOMPARE(format.serializeListRange(list, 2, 2),
		QStringLiteral("- третий"));
	QCOMPARE(format.serializeListRange(list, 5, 8), QString());
}

void TestMarkdown::markdownCardFormatCodeRange() {
	const Feed::MarkdownCardFormat format;
	const CodeBlock code{ QStringLiteral("cpp"), QStringLiteral("int a = 1;\nint b = 2;") };

	QCOMPARE(format.serializeCodeRange(code, 0, 10),
		QStringLiteral("```cpp\nint a = 1;\n```"));
	QCOMPARE(format.serializeCodeRange(code, 5, 5), QString());
	QCOMPARE(format.serializeCodeRange(code, -10, 200),
		QStringLiteral("```cpp\nint a = 1;\nint b = 2;\n```"));
}

void TestMarkdown::videoBlock() {
	const QString hash(64, QLatin1Char('a'));
	const QString source = QStringLiteral("media:") + hash;
	const auto blocks = parse(QStringLiteral("!video[%1](%2)\n\nтекст")
		.arg(QStringLiteral("ролик"), source));
	QCOMPARE(blocks.size(), 2);
	const auto* video = std::get_if<VideoBlock>(&blocks.first().content);
	QVERIFY(video);
	QCOMPARE(video->alt, QStringLiteral("ролик"));
	QCOMPARE(video->source, source);

	const QString serialized = toMarkdown(blocks);
	QVERIFY(serialized.contains(QStringLiteral("!video[ролик](media:")));
	const auto again = parse(serialized);
	QCOMPARE(again.size(), 2);
	QVERIFY(std::get_if<VideoBlock>(&again.first().content) != nullptr);

	// Встроенная ссылка внутри абзаца остаётся текстом — блок требует своей строки.
	const auto inlineText = parse(QStringLiteral("смотри !video[v](media:") + hash + QStringLiteral(")"));
	QVERIFY(firstAs<VideoBlock>(inlineText) == nullptr);
}

void TestMarkdown::fileBlock() {
	const QString hash(64, QLatin1Char('d'));
	const QString source = QStringLiteral("media:") + hash;
	const auto blocks = parse(QStringLiteral("!file[архив 2026.customext](%1)\n\nтекст")
		.arg(source));
	QCOMPARE(blocks.size(), 2);
	const auto* file = std::get_if<FileBlock>(&blocks.first().content);
	QVERIFY(file);
	QCOMPARE(file->name, QStringLiteral("архив 2026.customext"));
	QCOMPARE(file->source, source);

	const QString serialized = toMarkdown(blocks);
	QVERIFY(serialized.contains(QStringLiteral("!file[архив 2026.customext](media:")));
	const auto again = parse(serialized);
	QCOMPARE(again.size(), 2);
	QVERIFY(std::get_if<FileBlock>(&again.first().content) != nullptr);

	const auto inlineText = parse(QStringLiteral("смотри !file[a.zip](media:")
		+ hash + QStringLiteral(")"));
	QVERIFY(firstAs<FileBlock>(inlineText) == nullptr);
}

void TestMarkdown::packStickerToken() {
	const auto runs = parseInline(QStringLiteral("привет :fun_pack/cat_1: и :plain:"));
	bool foundPack = false;
	bool foundPlain = false;
	for (const auto& run : runs) {
		if (run.stickerId == QLatin1String("fun_pack/cat_1")) {
			foundPack = true;
		}
		if (run.stickerId == QLatin1String("plain")) {
			foundPlain = true;
		}
	}
	QVERIFY(foundPack);
	QVERIFY(foundPlain);

	const auto blocks = parse(QStringLiteral("стикер :fun_pack/cat_1:"));
	const auto* text = firstAs<TextBlock>(blocks);
	QVERIFY(text);
	const QString md = toMarkdown(blocks);
	QVERIFY(md.contains(QStringLiteral(":fun_pack/cat_1:")));
	QCOMPARE(parse(md).size(), 1);
}

void TestMarkdown::stickerBlockLine() {
	const auto blocks = parse(QStringLiteral(":fun_pack/cat_1:"));
	QCOMPARE(blocks.size(), 1);
	const auto* sticker = std::get_if<StickerBlock>(&blocks.first().content);
	QVERIFY(sticker != nullptr);
	QCOMPARE(sticker->stickerId, QStringLiteral("fun_pack/cat_1"));
	QCOMPARE(sticker->packName, QStringLiteral("fun_pack"));
	QCOMPARE(sticker->name, QStringLiteral("cat_1"));

	const QString md = toMarkdown(blocks);
	QVERIFY(md.contains(QStringLiteral(":fun_pack/cat_1:")));
	const auto again = parse(md);
	QCOMPARE(again.size(), 1);
	QVERIFY(std::get_if<StickerBlock>(&again.first().content) != nullptr);

	// Токен внутри фразы остаётся внутристрочным элементом текста.
	const auto mixed = parse(QStringLiteral(":fun_pack/cat_1: привет"));
	QCOMPARE(mixed.size(), 1);
	QVERIFY(std::get_if<TextBlock>(&mixed.first().content) != nullptr);
}

QTEST_MAIN(TestMarkdown)
#include "test_markdown.moc"
