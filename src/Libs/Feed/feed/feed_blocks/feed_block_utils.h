#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

#include <QFont>
#include <QFontMetricsF>
#include <QTextCharFormat>
#include <QTextLayout>

#include <memory>
#include <vector>

namespace Feed::detail {

/// Плейсхолдер стикера в QTextLayout: по нему вычисляется место картинки.
constexpr QChar kStickerPlaceholder(0xFFFC);

/// Шрифт заголовка: крупнее обычного текста, полужирный; h1 крупнее h6.
QFont headingFont(const QFont& base, int level);

/// Формат фрагмента: начертания из стиля, цвет фрагмента и оформление кода.
QTextCharFormat runFormat(const Markdown::TextRun& run,
	const BlockContext& context, const QFont& baseFont);

/// Текст для QTextLayout, форматы фрагментов и места стикеров.
struct ParagraphContent {
	QString text;
	QVector<QTextLayout::FormatRange> formats;

	struct Sticker {
		int position = 0;
		int length = 0;
		int width = 0;
		QPixmap pixmap;
	};
	QVector<Sticker> stickers;
};

/// Собрать текст абзаца из фрагментов. Стикер без картинки остаётся текстом
/// `:имя:`, чтобы содержимое не терялось.
ParagraphContent prepareParagraph(const QVector<Markdown::TextRun>& runs,
	const BlockContext& context, const QFont& baseFont);

/// Один абзац: разложенный текст и места картинок-стикеров.
struct ParagraphLayout {
	/// `QTextLayout` не копируется и не перемещается: он создаётся на месте.
	ParagraphLayout(const QString& text, const QFont& font)
		: layout(text, font) {}

	QTextLayout layout;
	QVector<QRectF> stickerRects;
	QVector<QPixmap> stickerPixmaps;
	qreal height = 0;
};

/// Разложить абзац по ширине и запомнить места стикеров.
void layoutParagraph(ParagraphLayout& entry, const ParagraphContent& content,
	const QFont& font, int width);

} // namespace Feed::detail
