#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_renderer.h"
#include "Libs/DataStream/paged_text/text_layout.h"

#include <QFontMetrics>
#include <QPair>
#include <QPainter>
#include <QSet>
#include <QtMath>

namespace {

/// Каретка, отложенная до отрисовки gutter.
///
/// При горизонтальной прокрутке начало строки уходит под область номеров
/// строк. Текст там прижимается, а каретка рисуется поверх gutter уже после
/// него и остаётся видимой.
struct PagedCaretLine {
	qreal x = 0;
	int y = 0;
	int height = 0;
};

} // namespace

void PagedTextRenderer::paint(QPainter& painter, const PagedTextPaintModel& model) {
	const QFontMetrics metrics(model.font);
	const int lineHeight = qMax(1, metrics.height());
	const int gutter = model.gutterWidth;
	const int viewportWidth = model.viewport.width();
	const int viewportHeight = model.viewport.height();
	const int horizontalOffset = model.wrapped ? 0 : model.horizontalScroll;

	painter.fillRect(model.viewport, model.palette.base());
	if (gutter > 0) {
		painter.fillRect(QRect(0, 0, gutter, viewportHeight),
			model.palette.alternateBase());
		painter.setPen(model.palette.mid().color());
		painter.drawLine(gutter - 1, 0, gutter - 1, viewportHeight);
	}

	// Подсказка пустого документа: рисуется на фоне до текста и каретки,
	// чтобы курсор оставался видимым поверх неё.
	if (!model.placeholder.isEmpty() && model.lineCount <= 1) {
		const QString only = model.rawLine ? model.rawLine(0) : QString();
		if (only.isEmpty()) {
			painter.setPen(model.palette.placeholderText().color());
			const QRect area(gutter + 4, 0,
				qMax(0, viewportWidth - gutter - 8), lineHeight);
			painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter,
				model.placeholder);
		}
	}

	const QColor selectionColor = model.palette.highlight().color();
	const QColor tokenColor = model.palette.highlight().color();
	const QColor searchColor = model.palette.highlight().color();
	const QColor currentSearchColor = model.palette.highlight().color();

	/// Строки с курсорами: фоновая подсветка всей логической строки.
	QSet<int> cursorLines;
	if (model.highlightCursorLines) {
		for (const PagedTextCaret& caret : model.carets) {
			cursorLines.insert(caret.line);
		}
	}

	QColor cursorLineColor = model.palette.highlight().color();
	cursorLineColor.setAlpha(45);
	const auto paintCursorLine = [&painter, &cursorLineColor, gutter, viewportWidth](
		int y, int height) {
		painter.fillRect(QRect(gutter, y, qMax(0, viewportWidth - gutter), height),
			cursorLineColor);
	};

	/// Подписи номеров строк: они рисуются поверх текста и вне прижима,
	/// чтобы горизонтальная прокрутка не заезжала в область номеров.
	QVector<QPair<QRectF, QString>> gutterLabels;
	/// Кнопки блоков: рисуются после текста, в колонке слева от номеров.
	QVector<QPair<QRectF, PagedFoldMarker>> foldButtons;
	/// Каретки: рисуются последними, поверх gutter.
	QVector<PagedCaretLine> carets;

	painter.save();
	// Область номеров строк не участвует в горизонтальной прокрутке: текст
	// прижимается к её правой границе и не накладывается на номера.
	if (gutter > 0) {
		painter.setClipRect(QRect(gutter, 0, qMax(0, viewportWidth - gutter),
			viewportHeight));
	}
	int y = -model.rowOffsetPx;
	for (int line = model.firstLine; line < model.lineCount && y < viewportHeight;
		line = model.nextLine ? model.nextLine(line) : line + 1) {
		const QString raw = model.rawLine ? model.rawLine(line) : QString();
		const QString text = model.displayLine ? model.displayLine(line) : raw;
		const bool cursorLine = cursorLines.contains(line);
		const PagedFoldMarker marker = model.foldMarker
			? model.foldMarker(line) : PagedFoldMarker();

		QVector<QTextLayout::FormatRange> formats;
		if (model.highlightSpans) {
			for (const PagedTextSpan& span : model.highlightSpans(line)) {
				const int from = qBound(0, span.start, text.size());
				const int to = qBound(0, span.start + span.length, text.size());
				if (to > from) {
					formats.append({ from, to - from, span.format });
				}
			}
		}

		TextLayout layout(text, model.font, model.wrapped,
			qMax(1, viewportWidth - gutter - 8), model.tabWidth, formats);
		const int visualCount = qMax(1, layout.lineCount());
		bool firstVisual = true;

		for (int visual = 0; visual < visualCount && y < viewportHeight; visual++) {
			const QTextLine textLine = layout.lineAt(visual);
			const int visualHeight = textLine.isValid()
				? qMax(1, qCeil(textLine.height())) : lineHeight;
			if (!textLine.isValid()) {
				if (cursorLine) {
					paintCursorLine(y, visualHeight);
				}
				if (firstVisual && gutter > 0 && model.lineNumbers) {
					gutterLabels.append(qMakePair(
						QRectF(model.foldGutterWidth, y,
							gutter - model.foldGutterWidth - 8, visualHeight),
						QString::number(line + 1)));
				}
				if (firstVisual && marker.valid) {
					foldButtons.append(qMakePair(
						QRectF(0, y, model.foldGutterWidth, visualHeight), marker));
				}
				firstVisual = false;

				// Пустая строка: каретка всё равно должна быть видна.
				if (model.hasFocus) {
					for (const PagedTextCaret& caret : model.carets) {
						if (caret.line != line) {
							continue;
						}
						carets.append({ qreal(gutter - horizontalOffset),
							y, visualHeight });
					}
				}

				y += visualHeight;
				continue;
			}

			const int segmentStart = textLine.textStart();
			const int segmentEnd = segmentStart + textLine.textLength();
			const auto xAt = [&textLine](int column) {
				return textLine.cursorToX(column);
			};

			if (cursorLine) {
				paintCursorLine(y, visualHeight);
			}

			if (!model.token.isEmpty() && model.token.size() >= 2) {
				int position = text.indexOf(model.token, 0, Qt::CaseSensitive);
				while (position >= 0) {
					const int from = qMax(position, segmentStart);
					const int to = qMin(position + model.token.size(), segmentEnd);
					if (to > from) {
						QColor color = tokenColor;
						color.setAlpha(80);
						const int x1 = qRound(xAt(from));
						const int x2 = qRound(xAt(to));
						painter.fillRect(gutter - horizontalOffset + x1, y,
							x2 - x1, visualHeight, color);
					}
					position = text.indexOf(model.token, position + model.token.size(),
						Qt::CaseSensitive);
				}
			}

			for (int i = 0; model.searchMatches && i < model.searchMatches->size(); i++) {
				const auto& match = model.searchMatches->at(i);
				if (match.line != line) {
					continue;
				}
				const int from = qMax(match.start, segmentStart);
				const int to = qMin(match.start + match.length, segmentEnd);
				if (to <= from) {
					continue;
				}
				QColor color = i == model.currentSearch
					? currentSearchColor : searchColor;
				color.setAlpha(i == model.currentSearch ? 220 : 120);
				const int x1 = qRound(xAt(from));
				const int x2 = qRound(xAt(to));
				painter.fillRect(gutter - horizontalOffset + x1, y,
					x2 - x1, visualHeight, color);
			}

			painter.setPen(model.palette.text().color());
			textLine.draw(&painter, QPointF(gutter - horizontalOffset, y));

			// Выделение рисуется поверх текста и подсветки: формат подсветки
			// может иметь собственный фон, который иначе перекрыл бы выделение.
			for (const PagedTextSelection& selection : model.selections) {
				if (line < selection.startLine || line > selection.endLine) {
					continue;
				}

				const int selectedFrom = line == selection.startLine
					? selection.startColumn : 0;
				const int selectedTo = line == selection.endLine
					? selection.endColumn : text.size();
				const int from = qMax(selectedFrom, segmentStart);
				const int to = qMin(selectedTo, segmentEnd);
				if (to > from) {
					QColor color = selectionColor;
					color.setAlpha(120);
					const int x1 = qRound(xAt(from));
					const int x2 = qRound(xAt(to));
					painter.fillRect(gutter - horizontalOffset + x1, y,
						x2 - x1, visualHeight, color);
				}
			}

			if (model.hasFocus) {
				for (const PagedTextCaret& caret : model.carets) {
					if (caret.line != line || caret.column < segmentStart) {
						continue;
					}
					const bool atSegmentEnd = caret.column == segmentEnd
						&& visual + 1 == visualCount;
					if (caret.column >= segmentEnd && !atSegmentEnd) {
						continue;
					}

					carets.append(
						{ gutter - horizontalOffset + xAt(caret.column),
							y, visualHeight });
				}
			}

			if (firstVisual && gutter > 0 && model.lineNumbers) {
				gutterLabels.append(qMakePair(
					QRectF(model.foldGutterWidth, y,
						gutter - model.foldGutterWidth - 8, visualHeight),
					QString::number(line + 1)));
				firstVisual = false;
			}
			if (firstVisual && marker.valid) {
				foldButtons.append(qMakePair(
					QRectF(0, y, model.foldGutterWidth, visualHeight), marker));
			}

			y += visualHeight;
		}
	}

	painter.restore();

	// Номера строк рисуются после текста: прижим на время отрисовки текста
	// уже снят, поэтому подписи остаются в своей области.
	if (gutter > 0 && model.lineNumbers) {
		painter.setPen(model.palette.placeholderText().color());
		for (const auto& label : gutterLabels) {
			painter.drawText(label.first, Qt::AlignRight | Qt::AlignVCenter,
				label.second);
		}
	}

	// Кнопки блоков: в свёрнутом состоянии остаётся одна кнопка «развернуть».
	if (model.foldGutterWidth > 0) {
		const int half = model.foldGutterWidth / 2;
		painter.setPen(model.palette.text().color());
		for (const auto& button : foldButtons) {
			const PagedFoldMarker& marker = button.second;
			const QRectF area = button.first;
			if (marker.folded) {
				painter.drawText(QRectF(area.left() + half, area.top(),
					half, area.height()), Qt::AlignCenter, QStringLiteral("▸"));
				continue;
			}

			if (marker.start) {
				painter.setPen(model.palette.placeholderText().color());
				painter.drawText(QRectF(area.left(), area.top(), half, area.height()),
					Qt::AlignCenter, QStringLiteral("⋯"));
			}
			painter.setPen(model.palette.text().color());
			const QString glyph = marker.end && !marker.start
				? QStringLiteral("▴") : QStringLiteral("▾");
			painter.drawText(QRectF(area.left() + half, area.top(),
				area.width() - half, area.height()), Qt::AlignCenter, glyph);
		}
	}

	// Каретка рисуется последней: при горизонтальной прокрутке она может
	// оказаться на области номеров строк, но должна оставаться видимой.
	if (model.hasFocus) {
		painter.setPen(model.palette.text().color());
		for (const PagedCaretLine& caret : carets) {
			painter.drawLine(QPointF(caret.x, caret.y),
				QPointF(caret.x, caret.y + caret.height));
		}
	}
}
