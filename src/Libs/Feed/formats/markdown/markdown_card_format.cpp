#include "Libs/Feed/formats/markdown/markdown_card_format.h"

#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown.h"

namespace Feed {
namespace {

/// Строка таблицы markdown: `| a | b |`. Для шапки (row == 0) добавляется
/// строка разделителей `| --- | --- |`.
QString tableRowMarkdown(const Markdown::TableBlock& table, int row) {
	if (row > 0) {
		const int index = row - 1;
		if (index >= table.rows.size()) {
			return QString();
		}

		return QStringLiteral("| %1 |")
			.arg(table.rows.at(index).join(QStringLiteral(" | ")));
	}

	int columns = qMax(1, table.headers.size());
	for (const auto& cells : table.rows) {
		columns = qMax(columns, cells.size());
	}

	QStringList separators;
	for (int index = 0; index < columns; index++) {
		separators.append(QStringLiteral("---"));
	}

	return QStringLiteral("| %1 |\n| %2 |")
		.arg(table.headers.join(QStringLiteral(" | ")),
			separators.join(QStringLiteral(" | ")));
}

} // namespace

QString MarkdownCardFormat::name() const {
	return QStringLiteral("markdown");
}

QString MarkdownCardFormat::mimeType() const {
	return QStringLiteral("text/markdown");
}

Markdown::BlockList MarkdownCardFormat::parseBlocks(const QString& text) const {
	return Markdown::parse(text);
}

QString MarkdownCardFormat::serializeBlocks(
	const Markdown::BlockList& blocks) const {
	return Markdown::toMarkdown(blocks);
}

QString MarkdownCardFormat::serializeTableRange(const Markdown::TableBlock& table,
	int firstRow, int lastRow) const {
	const int rowCount = 1 + static_cast<int>(table.rows.size());
	firstRow = qMax(0, firstRow);
	lastRow = qMin(lastRow, rowCount - 1);
	if (firstRow > lastRow || firstRow >= rowCount) {
		return QString();
	}

	QStringList rows;
	for (int row = firstRow; row <= lastRow; row++) {
		rows.append(tableRowMarkdown(table, row));
	}

	return rows.join(QLatin1Char('\n'));
}

QString MarkdownCardFormat::serializeListRange(const Markdown::ListBlock& list,
	int firstIndex, int lastIndex) const {
	const int count = static_cast<int>(list.entries.size());
	firstIndex = qMax(0, firstIndex);
	lastIndex = qMin(lastIndex, count - 1);
	if (firstIndex > lastIndex || firstIndex >= count) {
		return QString();
	}

	// Общий сборщик `Markdown::toMarkdown` пишет пункты через перевод строки
	// и убирает пустой хвост — результат совпадает со склейкой строк пунктов.
	Markdown::ListBlock slice;
	for (int index = firstIndex; index <= lastIndex; index++) {
		slice.entries.append(list.entries.at(index));
	}

	Markdown::Block block;
	block.content = slice;
	return Markdown::toMarkdown({ block });
}

QString MarkdownCardFormat::serializeCodeRange(const Markdown::CodeBlock& code,
	int from, int to) const {
	from = qBound(0, from, static_cast<int>(code.text.size()));
	to = qBound(0, to, static_cast<int>(code.text.size()));
	if (from >= to) {
		return QString();
	}

	// Кусок кода уходит в ограждении с языком блока: без него вставка потеряла
	// бы язык и превратилась бы в обычный текст.
	const QString part = code.text.mid(from, to - from);
	return QStringLiteral("```%1\n%2\n```").arg(code.language, part);
}

} // namespace Feed
