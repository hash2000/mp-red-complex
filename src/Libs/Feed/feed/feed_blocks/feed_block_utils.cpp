#include "Libs/Feed/feed/feed_blocks/feed_block_utils.h"

#include <QFontMetrics>

namespace Feed::detail {

QFont headingFont(const QFont& base, int level) {
	// Заголовки крупнее обычного текста и полужирные; h1 крупнее h6.
	static constexpr double kScales[] = { 0.0, 1.7, 1.45, 1.28, 1.16, 1.08, 1.04 };
	const int bounded = qBound(1, level, 6);
	QFont font = base;
	font.setPointSizeF(base.pointSizeF() * kScales[bounded]);
	font.setBold(true);
	return font;
}

QTextCharFormat runFormat(const Markdown::TextRun& run,
	const BlockContext& context, const QFont& baseFont) {
	QTextCharFormat format;
	QFont font = baseFont;
	if (run.style & Markdown::TextCode) {
		font = context.theme.codeFont;
		format.setBackground(QBrush(context.theme.codeBackground));
	}
	if (run.style & Markdown::TextBold) {
		font.setWeight(QFont::Bold);
	}
	font.setItalic((run.style & Markdown::TextItalic) != 0);
	font.setStrikeOut((run.style & Markdown::TextStrikeOut) != 0);
	font.setUnderline((run.style & Markdown::TextUnderline) != 0);
	format.setFont(font);

	// Цвет: явный цвет разметки важнее, затем код и зачёркнутый текст
	// читаются отдельно от основного.
	if (run.color.isValid()) {
		format.setForeground(run.color);
	}
	else if (run.style & Markdown::TextStrikeOut) {
		format.setForeground(context.theme.mutedText);
	}
	else if (run.style & Markdown::TextCode) {
		format.setForeground(context.theme.accent);
	}
	else {
		format.setForeground(context.theme.text);
	}

	return format;
}

ParagraphContent prepareParagraph(const QVector<Markdown::TextRun>& runs,
	const BlockContext& context, const QFont& baseFont) {
	ParagraphContent content;
	QFontMetrics metrics(baseFont);

	for (const auto& run : runs) {
		if (!run.stickerId.isEmpty()) {
			QPixmap pixmap;
			if (context.stickers) {
				pixmap = context.stickers(run.stickerId);
			}
			if (!pixmap.isNull()) {
				// Стикер встаёт размером со строку и занимает столько
				// пробелов, сколько нужно его ширине.
				const int size = qMax(16, qRound(metrics.height() * 1.6));
				QPixmap scaled = pixmap.scaled(size, size, Qt::KeepAspectRatio,
					Qt::SmoothTransformation);
				const int spaces = qMax(1, qRound(double(scaled.width())
					/ qMax(1, metrics.horizontalAdvance(QLatin1Char(' ')))));
				const int position = content.text.size();
				content.text += QString(spaces, kStickerPlaceholder);
				content.stickers.append({ position, spaces, scaled.width(), scaled });
				continue;
			}

			// Картинки нет: стикер виден как имя, чтобы текст не терялся.
			const QString name = QStringLiteral(":%1:").arg(run.stickerId);
			QTextLayout::FormatRange range;
			range.start = content.text.size();
			range.length = name.size();
			range.format = runFormat(run, context, baseFont);
			range.format.setForeground(context.theme.accent);
			content.text += name;
			content.formats.append(range);
			continue;
		}

		QTextLayout::FormatRange range;
		range.start = content.text.size();
		range.length = run.text.size();
		range.format = runFormat(run, context, baseFont);
		content.text += run.text;
		content.formats.append(range);
	}

	return content;
}

void layoutParagraph(ParagraphLayout& entry, const ParagraphContent& content,
	const QFont& font, int width) {
	if (!content.formats.isEmpty()) {
		entry.layout.setFormats(content.formats);
	}

	QTextOption option;
	option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
	entry.layout.setTextOption(option);

	entry.layout.beginLayout();
	qreal height = 0;
	while (true) {
		QTextLine line = entry.layout.createLine();
		if (!line.isValid()) {
			break;
		}
		line.setLineWidth(width);
		line.setPosition(QPointF(0, height));
		height += line.height();
	}
	entry.layout.endLayout();
	// Пустой абзац (например, одна картинка) всё равно занимает строку.
	entry.height = height > 0 ? height : QFontMetricsF(font).height();

	for (const auto& sticker : content.stickers) {
		qreal x = 0;
		for (int index = 0; index < entry.layout.lineCount(); index++) {
			const QTextLine line = entry.layout.lineAt(index);
			if (sticker.position >= line.textStart()
				&& sticker.position < line.textStart() + line.textLength()) {
				x = line.cursorToX(sticker.position);
				const QRectF rect(x, line.y(), sticker.width, line.height());
				entry.stickerRects.append(rect);
				break;
			}
		}
		entry.stickerPixmaps.append(sticker.pixmap);
	}
}

} // namespace Feed::detail
