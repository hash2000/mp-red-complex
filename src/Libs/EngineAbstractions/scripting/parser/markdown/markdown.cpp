#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown.h"

#include <QHash>
#include <QRegularExpression>
#include <QStringList>

namespace Markdown {
namespace {

/// Открыть фрагмент с накопленным стилем.
void appendRun(QVector<TextRun>* runs, const QString& text, int style,
	const QColor& color) {
	if (text.isEmpty()) {
		return;
	}

	if (!runs->isEmpty()) {
		TextRun& last = runs->last();
		// Подряд идущие фрагменты одного стиля и цвета склеиваются: лишних
		// фрагментов у одной строки быть не должно.
		if (last.style == style && last.stickerId.isEmpty()
			&& last.color == color) {
			last.text += text;
			return;
		}
	}

	TextRun run;
	run.text = text;
	run.style = style;
	run.color = color;
	runs->append(run);
}

bool isListItem(const QString& line, QRegularExpressionMatch* match) {
	static const QRegularExpression pattern(
		QStringLiteral("^(\\s*)([-*+]|\\d{1,9}[.)])\\s+(.*)$"));
	*match = pattern.match(line);
	return match->hasMatch();
}

/// Ширина ведёт отступ вложенности: пробелы считаются как есть, табуляция —
/// как четыре пробела (так markdown понимает вложенные списки).
int indentWidth(const QString& indent) {
	int width = 0;
	for (const auto& symbol : indent) {
		width += symbol == QLatin1Char('\t') ? 4 : 1;
	}

	return width;
}

bool isTableSeparator(const QString& line) {
	static const QRegularExpression pattern(
		QStringLiteral("^\\s*\\|?\\s*:?-{1,}:?\\s*(\\|\\s*:?-{1,}:?\\s*)*\\|?\\s*$"));
	return pattern.match(line).hasMatch();
}

QStringList splitTableRow(const QString& line) {
	QString row = line.trimmed();
	if (row.startsWith(QLatin1Char('|'))) {
		row.remove(0, 1);
	}
	if (row.endsWith(QLatin1Char('|')) && !row.endsWith(QLatin1String("\\|"))) {
		row.chop(1);
	}

	QStringList cells;
	QString cell;
	for (int index = 0; index < row.size(); index++) {
		const QChar symbol = row.at(index);
		// Экранированная черта принадлежит тексту ячейки.
		if (symbol == QLatin1Char('\\') && index + 1 < row.size()
			&& row.at(index + 1) == QLatin1Char('|')) {
			cell += QLatin1Char('|');
			index++;
			continue;
		}
		if (symbol == QLatin1Char('|')) {
			cells.append(cell.trimmed());
			cell.clear();
			continue;
		}
		cell += symbol;
	}
	cells.append(cell.trimmed());
	return cells;
}

/// Признак чек-листа в начале пункта: `[ ]` или `[x]`.
bool takeCheckMark(QString* text, bool* checked) {
	const QString trimmed = text->trimmed();
	static const QRegularExpression pattern(
		QStringLiteral("^\\[([ xX])\\]\\s+(.*)$"));
	const auto match = pattern.match(trimmed);
	if (!match.hasMatch()) {
		return false;
	}

	*checked = match.captured(1).compare(QLatin1String(" "), Qt::CaseInsensitive) != 0;
	*text = match.captured(2);
	return true;
}

/// Ограждение блока кода: ``` или ~~~ с необязательным языком.
bool fenceLanguage(const QString& line, QString* language) {
	const QString trimmed = line.trimmed();
	if (!trimmed.startsWith(QLatin1String("```"))
		&& !trimmed.startsWith(QLatin1String("~~~"))) {
		return false;
	}

	*language = trimmed.mid(3).trimmed();
	return true;
}

/// Цвет фрагмента: `{color:#RRGGBB}`. Возвращает длину разметки.
int openColor(const QString& text, int index, QColor* color) {
	if (text.at(index) != QLatin1Char('{')) {
		return 0;
	}

	static const QRegularExpression pattern(
		QStringLiteral("^\\{color:(#[0-9A-Fa-f]{3,8}|[A-Za-z]{3,20})\\}"));
	const auto match = pattern.match(text.mid(index));
	if (!match.hasMatch()) {
		return 0;
	}

	const QColor parsed(match.captured(1));
	if (!parsed.isValid()) {
		return 0;
	}

	*color = parsed;
	return match.capturedLength(0);
}

constexpr int kCloseColorLength = 8; // "{/color}"

QStringList splitLines(const QString& text) {
	QString normalized = text;
	normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
	normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
	return normalized.split(QLatin1Char('\n'));
}

} // namespace

QVector<TextRun> parseInline(const QString& text) {
	QVector<TextRun> runs;
	if (text.isEmpty()) {
		return runs;
	}

	// Стек начертаний: маркер раскрывается парой символов, поэтому
	// вложенность поддерживается любой глубины.
	int style = TextNormal;
	// Стек цветов: `{color:…}` тоже парный, вложенность допустима.
	QVector<QColor> colors;
	QString buffer;
	int index = 0;

	const auto currentColor = [&colors]() {
		return colors.isEmpty() ? QColor() : colors.last();
	};
	const auto flush = [&runs, &buffer, &style, &currentColor]() {
		appendRun(&runs, buffer, style, currentColor());
		buffer.clear();
	};

	while (index < text.size()) {
		const QChar symbol = text.at(index);

		// Экранирование: следующий символ попадает в текст как есть.
		if (symbol == QLatin1Char('\\') && index + 1 < text.size()) {
			buffer += text.at(index + 1);
			index += 2;
			continue;
		}

		if (text.mid(index, 2) == QLatin1String("**")) {
			flush();
			style ^= TextBold;
			index += 2;
			continue;
		}
		if (text.mid(index, 2) == QLatin1String("__")) {
			flush();
			style ^= TextBold;
			index += 2;
			continue;
		}
		if (text.mid(index, 2) == QLatin1String("~~")) {
			flush();
			style ^= TextStrikeOut;
			index += 2;
			continue;
		}
		if (text.mid(index, 3).compare(QLatin1String("<u>"), Qt::CaseInsensitive) == 0) {
			flush();
			style |= TextUnderline;
			index += 3;
			continue;
		}
		if (text.mid(index, 4).compare(QLatin1String("</u>"), Qt::CaseInsensitive) == 0) {
			flush();
			style &= ~TextUnderline;
			index += 4;
			continue;
		}
		if (text.mid(index, kCloseColorLength) == QLatin1String("{/color}")) {
			flush();
			if (!colors.isEmpty()) {
				colors.removeLast();
			}
			index += kCloseColorLength;
			continue;
		}
		if (symbol == QLatin1Char('{')) {
			QColor parsed;
			const int length = openColor(text, index, &parsed);
			if (length > 0) {
				flush();
				colors.append(parsed);
				index += length;
				continue;
			}
		}
		if (symbol == QLatin1Char('`')) {
			const int closing = text.indexOf(QLatin1Char('`'), index + 1);
			if (closing > index) {
				flush();
				// Содержимое без самих обратных кавычек; индекс переносим за
				// закрывающую кавычку.
				appendRun(&runs, text.mid(index + 1, closing - index - 1),
					style | TextCode, currentColor());
				index = closing + 1;
				continue;
			}
		}
		if (symbol == QLatin1Char('*') || symbol == QLatin1Char('_')) {
			flush();
			style ^= TextItalic;
			index++;
			continue;
		}
		if (symbol == QLatin1Char(':')) {
			// Стикер: `:имя:` или `:пак/имя:` — картинку отдаёт поставщик ленты.
			static const QRegularExpression stickerPattern(
				QStringLiteral("^:([A-Za-z0-9_./+\\-]{1,120}):"));
			const auto match = stickerPattern.match(text.mid(index));
			if (match.hasMatch()) {
				flush();
				TextRun run;
				run.text = match.captured(1);
				run.stickerId = match.captured(1);
				run.color = currentColor();
				runs.append(run);
				index += match.capturedLength(0);
				continue;
			}
		}

		buffer += symbol;
		index++;
	}

	flush();
	return runs;
}

BlockList parse(const QString& text) {
	BlockList blocks;
	const QStringList lines = splitLines(text);

	int index = 0;
	QVector<Paragraph> paragraph;
	// Накопленный список: вложенность определяется отступом строки.
	ListBlock list;
	bool listStarted = false;
	// Номер по уровню вложенности для нумерованных списков.
	QHash<int, int> listCounters;

	const auto flushParagraph = [&blocks, &paragraph]() {
		if (paragraph.isEmpty()) {
			return;
		}

		Block block;
		TextBlock textBlock;
		textBlock.paragraphs = paragraph;
		block.content = textBlock;
		blocks.append(block);
		paragraph.clear();
	};
	const auto flushList = [&blocks, &list, &listStarted, &listCounters]() {
		if (!listStarted) {
			return;
		}

		Block block;
		block.content = list;
		blocks.append(block);
		list = ListBlock();
		listStarted = false;
		listCounters.clear();
	};

	while (index < lines.size()) {
		const QString line = lines.at(index);
		const QString trimmed = line.trimmed();

		QString language;
		if (fenceLanguage(line, &language)) {
			flushParagraph();
			flushList();

			CodeBlock code;
			code.language = language;
			QStringList body;
			index++;
			while (index < lines.size()) {
				QString closing;
				if (fenceLanguage(lines.at(index), &closing)
					&& closing.isEmpty()) {
					index++;
					break;
				}
				body.append(lines.at(index));
				index++;
			}

			code.text = body.join(QLatin1Char('\n'));
			Block block;
			block.content = code;
			blocks.append(block);
			continue;
		}

		if (trimmed.isEmpty()) {
			flushParagraph();
			flushList();
			index++;
			continue;
		}

		if (trimmed.startsWith(QLatin1Char('#'))) {
			static const QRegularExpression headingPattern(
				QStringLiteral("^(#{1,6})\\s+(.*)$"));
			const auto match = headingPattern.match(trimmed);
			if (match.hasMatch()) {
				flushParagraph();
				flushList();

				Block block;
				TextBlock textBlock;
				textBlock.headingLevel = match.captured(1).size();
				Paragraph heading;
				heading.runs = parseInline(match.captured(2).trimmed());
				textBlock.paragraphs.append(heading);
				block.content = textBlock;
				blocks.append(block);
				index++;
				continue;
			}
		}

		// Строка целиком из одного токена `:пак/имя:` — самостоятельный стикер,
		// а не внутристрочный фрагмент с уменьшением под шрифт.
		static const QRegularExpression stickerLinePattern(
			QStringLiteral("^:([A-Za-z0-9_./+\\-]{1,120}):$"));
		const auto stickerMatch = stickerLinePattern.match(trimmed);
		if (stickerMatch.hasMatch()) {
			flushParagraph();
			flushList();

			StickerBlock sticker;
			sticker.stickerId = stickerMatch.captured(1);
			if (sticker.stickerId.contains(QLatin1Char('/'))) {
				sticker.packName = sticker.stickerId.section(QLatin1Char('/'), 0, 0);
				sticker.name = sticker.stickerId.section(QLatin1Char('/'), 1);
			}
			else {
				sticker.name = sticker.stickerId;
			}
			Block block;
			block.content = sticker;
			blocks.append(block);
			index++;
			continue;
		}

		static const QRegularExpression videoPattern(
			QStringLiteral("^!video\\[([^\\]]*)\\]\\(([^\\)]+)\\)$"),
			QRegularExpression::CaseInsensitiveOption);
		const auto videoMatch = videoPattern.match(trimmed);
		if (videoMatch.hasMatch()) {
			flushParagraph();
			flushList();

			VideoBlock video;
			video.alt = videoMatch.captured(1);
			video.source = videoMatch.captured(2).trimmed();
			Block block;
			block.content = video;
			blocks.append(block);
			index++;
			continue;
		}

		static const QRegularExpression filePattern(
			QStringLiteral("^!file\\[([^\\]]*)\\]\\(([^\\)]+)\\)$"),
			QRegularExpression::CaseInsensitiveOption);
		const auto fileMatch = filePattern.match(trimmed);
		if (fileMatch.hasMatch()) {
			flushParagraph();
			flushList();

			FileBlock file;
			file.name = fileMatch.captured(1);
			file.source = fileMatch.captured(2).trimmed();
			Block block;
			block.content = file;
			blocks.append(block);
			index++;
			continue;
		}

		static const QRegularExpression imagePattern(
			QStringLiteral("^!\\[([^\\]]*)\\]\\(([^\\)]+)\\)$"));
		const auto imageMatch = imagePattern.match(trimmed);
		if (imageMatch.hasMatch()) {
			flushParagraph();
			flushList();

			ImageBlock image;
			image.alt = imageMatch.captured(1);
			image.source = imageMatch.captured(2).trimmed();
			image.animated = image.source.endsWith(QLatin1String(".gif"),
				Qt::CaseInsensitive);
			Block block;
			block.content = image;
			blocks.append(block);
			index++;
			continue;
		}

		if (trimmed.startsWith(QLatin1Char('|'))
			&& index + 1 < lines.size()
			&& isTableSeparator(lines.at(index + 1))) {
			flushParagraph();
			flushList();

			TableBlock table;
			table.headers = splitTableRow(trimmed);
			index += 2;
			while (index < lines.size()
				&& lines.at(index).trimmed().startsWith(QLatin1Char('|'))) {
				table.rows.append(splitTableRow(lines.at(index)));
				index++;
			}

			Block block;
			block.content = table;
			blocks.append(block);
			continue;
		}

		QRegularExpressionMatch itemMatch;
		if (isListItem(line, &itemMatch)) {
			flushParagraph();

			const int level = indentWidth(itemMatch.captured(1)) / 2;
			const QString marker = itemMatch.captured(2);
			QString body = itemMatch.captured(3);

			ListEntry entry;
			entry.level = level;
			entry.ordered = marker.at(0).isDigit();
			if (entry.ordered) {
				entry.number = QStringView(marker).left(marker.size() - 1).toInt();
				listCounters[level] = entry.number;
			}
			else {
				entry.number = ++listCounters[level];
			}
			// Вложенный список начинается заново после возврата на уровень.
			for (auto counter = listCounters.begin(); counter != listCounters.end();) {
				if (counter.key() > level) {
					counter = listCounters.erase(counter);
					continue;
				}
				counter++;
			}

			bool checked = false;
			if (takeCheckMark(&body, &checked)) {
				entry.checkable = true;
				entry.checked = checked;
			}
			entry.runs = parseInline(body);
			list.entries.append(entry);
			listStarted = true;
			index++;
			continue;
		}

		flushList();

		Paragraph paragraphLine;
		paragraphLine.runs = parseInline(line.trimmed());
		paragraph.append(paragraphLine);
		index++;
	}

	flushParagraph();
	flushList();
	return blocks;
}

QString toPlainText(const BlockList& blocks) {
	QStringList lines;
	const auto runsText = [](const QVector<TextRun>& runs) {
		QString result;
		for (const auto& run : runs) {
			result += run.stickerId.isEmpty()
				? run.text : QStringLiteral(":%1:").arg(run.stickerId);
		}
		return result;
	};

	for (const auto& block : blocks) {
		if (const auto* text = std::get_if<TextBlock>(&block.content)) {
			for (const auto& paragraph : text->paragraphs) {
				lines.append(runsText(paragraph.runs));
			}
			continue;
		}
		if (const auto* code = std::get_if<CodeBlock>(&block.content)) {
			lines.append(code->text);
			continue;
		}
		if (const auto* table = std::get_if<TableBlock>(&block.content)) {
			lines.append(table->headers.join(QStringLiteral(" | ")));
			for (const auto& row : table->rows) {
				lines.append(row.join(QStringLiteral(" | ")));
			}
			continue;
		}
		if (const auto* image = std::get_if<ImageBlock>(&block.content)) {
			lines.append(QStringLiteral("![%1](%2)")
				.arg(image->alt, image->source));
			continue;
		}
		if (const auto* video = std::get_if<VideoBlock>(&block.content)) {
			lines.append(QStringLiteral("!video[%1](%2)")
				.arg(video->alt, video->source));
			continue;
		}
		if (const auto* file = std::get_if<FileBlock>(&block.content)) {
			lines.append(QStringLiteral("!file[%1](%2)")
				.arg(file->name, file->source));
			continue;
		}
		if (const auto* sticker = std::get_if<StickerBlock>(&block.content)) {
			lines.append(QStringLiteral(":%1:").arg(sticker->stickerId));
			continue;
		}
		if (const auto* list = std::get_if<ListBlock>(&block.content)) {
			for (const auto& entry : list->entries) {
				QString prefix = entry.ordered
					? QStringLiteral("%1.").arg(entry.number)
					: QStringLiteral("-");
				if (entry.checkable) {
					prefix += entry.checked
						? QStringLiteral(" [x]") : QStringLiteral(" [ ]");
				}
				lines.append(QString(entry.level * 2, QLatin1Char(' '))
					+ prefix + QLatin1Char(' ') + runsText(entry.runs));
			}
		}
	}

	return lines.join(QLatin1Char('\n'));
}

QString toMarkdown(const BlockList& blocks) {
	// Обратное преобразование к `parse`: блоки и фрагменты снова получают
	// разметку. Собирать заново по тексту нельзя — начертания и цвет живут в
	// фрагментах, а не в строках, и потерялись бы при копировании.
	QStringList lines;
	const auto runsMarkdown = [](const QVector<TextRun>& runs) {
		QString result;
		for (const auto& run : runs) {
			if (!run.stickerId.isEmpty()) {
				result += QStringLiteral(":%1:").arg(run.stickerId);
				continue;
			}

			// Цвет оборачивает фрагмент снаружи, начертания — внутри: так
			// пара `{color:…}` не разрывает жирный фрагмент на две части.
			QString text = run.text;
			if (text.isEmpty()) {
				continue;
			}

			// Экранирование возвращает тексту символы, которые `parseInline`
			// принял бы за разметку.
			text.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
			text.replace(QLatin1Char('`'), QStringLiteral("\\`"));

			if (run.style & TextCode) {
				result += QLatin1Char('`') + text + QLatin1Char('`');
				continue;
			}

			if (run.style & TextStrikeOut) {
				text = QStringLiteral("~~%1~~").arg(text);
			}
			if (run.style & TextUnderline) {
				text = QStringLiteral("<u>%1</u>").arg(text);
			}
			if (run.style & TextItalic) {
				text = QLatin1Char('*') + text + QLatin1Char('*');
			}
			if (run.style & TextBold) {
				text = QStringLiteral("**%1**").arg(text);
			}
			if (run.color.isValid()) {
				text = QStringLiteral("{color:%1}%2{/color}")
					.arg(run.color.name(), text);
			}

			result += text;
		}
		return result;
	};

	for (const auto& block : blocks) {
		if (const auto* text = std::get_if<TextBlock>(&block.content)) {
			// Заголовок — один абзац с решётками, обычный блок — абзацы через
			// пустую строку.
			if (text->headingLevel > 0) {
				const QString prefix(text->headingLevel, QLatin1Char('#'));
				for (const auto& paragraph : text->paragraphs) {
					lines.append(prefix + QLatin1Char(' ') + runsMarkdown(paragraph.runs));
				}
				continue;
			}

			for (const auto& paragraph : text->paragraphs) {
				lines.append(runsMarkdown(paragraph.runs));
			}
			lines.append(QString());
			continue;
		}
		if (const auto* code = std::get_if<CodeBlock>(&block.content)) {
			lines.append(QStringLiteral("```%1").arg(code->language));
			lines.append(code->text);
			lines.append(QStringLiteral("```"));
			lines.append(QString());
			continue;
		}
		if (const auto* table = std::get_if<TableBlock>(&block.content)) {
			lines.append(QStringLiteral("| %1 |")
				.arg(table->headers.join(QStringLiteral(" | "))));
			QStringList columns;
			for (int index = 0; index < table->headers.size(); index++) {
				columns.append(QStringLiteral("---"));
			}
			if (columns.isEmpty()) {
				columns.append(QStringLiteral("---"));
			}
			lines.append(QStringLiteral("| %1 |")
				.arg(columns.join(QStringLiteral(" | "))));
			for (const auto& row : table->rows) {
				lines.append(QStringLiteral("| %1 |")
					.arg(row.join(QStringLiteral(" | "))));
			}
			lines.append(QString());
			continue;
		}
		if (const auto* image = std::get_if<ImageBlock>(&block.content)) {
			lines.append(QStringLiteral("![%1](%2)")
				.arg(image->alt, image->source));
			lines.append(QString());
			continue;
		}
		if (const auto* video = std::get_if<VideoBlock>(&block.content)) {
			lines.append(QStringLiteral("!video[%1](%2)")
				.arg(video->alt, video->source));
			lines.append(QString());
			continue;
		}
		if (const auto* file = std::get_if<FileBlock>(&block.content)) {
			lines.append(QStringLiteral("!file[%1](%2)")
				.arg(file->name, file->source));
			lines.append(QString());
			continue;
		}
		if (const auto* sticker = std::get_if<StickerBlock>(&block.content)) {
			lines.append(QStringLiteral(":%1:").arg(sticker->stickerId));
			lines.append(QString());
			continue;
		}
		if (const auto* list = std::get_if<ListBlock>(&block.content)) {
			for (const auto& entry : list->entries) {
				QString prefix = entry.ordered
					? QStringLiteral("%1.").arg(entry.number)
					: QStringLiteral("-");
				if (entry.checkable) {
					prefix += entry.checked
						? QStringLiteral(" [x]") : QStringLiteral(" [ ]");
				}
				lines.append(QString(entry.level * 2, QLatin1Char(' '))
					+ prefix + QLatin1Char(' ') + runsMarkdown(entry.runs));
			}
			lines.append(QString());
		}
	}

	// Пустые строки разделяют блоки, но висящий хвост из них не нужен.
	while (!lines.isEmpty() && lines.last().isEmpty()) {
		lines.removeLast();
	}
	return lines.join(QLatin1Char('\n'));
}

} // namespace Markdown
