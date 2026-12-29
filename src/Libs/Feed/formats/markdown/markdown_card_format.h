#pragma once
#include "Libs/Feed/formats/feed_card_format.h"

namespace Feed {

/// Реализация `IFeedCardFormat` для markdown.
///
/// Разбирает текст через `Markdown::parse` и собирает карточки и выделенные
/// диапазоны таблиц, списков и кода обратно в markdown, сохраняя разметку для
/// вставки в редактор или повторного разбора.
class MarkdownCardFormat final : public IFeedCardFormat {
public:
	QString name() const override;
	QString mimeType() const override;

	Markdown::BlockList parseBlocks(const QString& text) const override;
	QString serializeBlocks(const Markdown::BlockList& blocks) const override;
	QString serializeTableRange(const Markdown::TableBlock& table,
		int firstRow, int lastRow) const override;
	QString serializeListRange(const Markdown::ListBlock& list,
		int firstIndex, int lastIndex) const override;
	QString serializeCodeRange(const Markdown::CodeBlock& code,
		int from, int to) const override;
};

} // namespace Feed
