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

/// Отметка строки в левой полосе полосы: курсор, выделенное слово или
/// найденное совпадение поиска. Отметка — вертикальный отрезок высотой
/// с экранную строку, поэтому при переносе она стоит ровно на той строке,
/// где на самом деле находится каретка (или найденный текст).
struct PagedMarkRow {
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;
	QColor color;
};

} // namespace

void PagedTextRenderer::paint(QPainter& painter, const PagedTextPaintModel& model) {
	const QFontMetrics metrics(model.font);
	const int lineHeight = qMax(1, metrics.height());
	const int gutter = model.gutterWidth;
	const int viewportWidth = model.viewport.width();
	const int viewportHeight = model.viewport.height();
	const int horizontalOffset = model.wrapped ? 0 : model.horizontalScroll;
	// Полоса отметок — левая часть колонки кнопок блоков: три узкие
	// вертикальные линии. Слева — строки с курсорами, правее — вхождения
	// выделенного слова, ещё правее — найденные совпадения поиска.
	const int markLineWidth = 3;
	const int markGap = 2;
	const int markStep = markLineWidth + markGap;
	const int markLeft = model.markStripLeft;
	const int buttonLeft = model.foldGutterOffset;
	const int buttonWidth = model.foldGutterWidth;

	painter.fillRect(model.viewport, model.palette.base());
	if (gutter > 0) {
		painter.fillRect(QRect(0, 0, gutter, viewportHeight),
			model.palette.alternateBase());
		if (model.markStripWidth > 0) {
			// Полоса отметок: своя подложка и разделительные линии. Ширина
			// зарезервирована всегда, поэтому отметки не сдвигают номера и текст.
			painter.fillRect(QRect(markLeft, 0, model.markStripWidth, viewportHeight),
				model.foldTheme.gutterBackground());
			painter.setPen(model.foldTheme.gutterBorder());
			painter.drawLine(markLeft, 0, markLeft, viewportHeight);
			painter.drawLine(markLeft + model.markStripWidth, 0,
				markLeft + model.markStripWidth, viewportHeight);
		}
		if (model.foldGutterWidth > 0) {
			// Колонка кнопок отделена от отметок и видна даже пустой.
			painter.fillRect(QRect(buttonLeft, 0, buttonWidth, viewportHeight),
				model.foldTheme.gutterBackground());
			painter.setPen(model.foldTheme.gutterBorder());
			painter.drawLine(buttonLeft, 0, buttonLeft, viewportHeight);
		}
		painter.setPen(model.palette.mid().color());
		painter.drawLine(gutter - 1, 0, gutter - 1, viewportHeight);
	}

	// Подсказка пустого документа: рисуется на фоне до текста и каретки,
	// чтобы курсор оставался видимым поверх неё.
	if (!model.placeholder.isEmpty() && model.lineCount <= 1) {
		const QString only = model.rawLine ? model.rawLine(0) : QString();
		if (only.isEmpty()) {
			painter.save();
			// Подсказка рисуется тем же шрифтом, что и текст редактора:
			// иначе её строки не совпадают по высоте с сеткой строк.
			painter.setFont(model.font);
			painter.setPen(model.palette.placeholderText().color());

			const int width = qMax(0, viewportWidth - gutter - 8);
			const auto placeholderLines = model.placeholder.split(QLatin1Char('\n'));
			int y = 0;
			for (const auto& line : placeholderLines) {
				if (y >= viewportHeight) {
					break;
				}

				const QRect area(gutter + 4, y, width, lineHeight);
				painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, line);
				y += lineHeight;
			}
			painter.restore();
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
	QColor blockColor = model.foldTheme.blockBackground().isValid()
		? model.foldTheme.blockBackground()
		: model.palette.highlight().color();
	if (!model.foldTheme.blockBackground().isValid()) {
		blockColor.setAlpha(18);
	}
	/// Подписи номеров строк: они рисуются поверх текста и вне прижима,
	/// чтобы горизонтальная прокрутка не заезжала в область номеров.
	QVector<QPair<QRectF, QString>> gutterLabels;
	/// Кнопки блоков: рисуются после текста, в колонке слева от номеров.
	QVector<QPair<QRectF, PagedFoldMarker>> foldButtons;
	/// Отметки строк — рисуются после текста, в полосе отметок gutter.
	QVector<PagedMarkRow> markRows;
	/// Каретки: рисуются последними, поверх gutter.
	QVector<PagedCaretLine> carets;

	// Отметка в полосе слева от кнопок блоков: вертикальный отрезок высотой
	// с экранную строку. При переносе таких строк на одной логической строке
	// несколько, поэтому отметка привязана к той экранной строке, где на самом
	// деле находится каретка или совпадение.
	const auto addMark = [&markRows, markLeft, markLineWidth, markStep](
		int column, int y, int height, const QColor& color) {
		if (!color.isValid() || height <= 0) {
			return;
		}
		markRows.append({ markLeft + column * markStep, y, markLineWidth,
			height, color });
	};

	const auto paintCursorLine = [&painter, &cursorLineColor, gutter, viewportWidth](
		int y, int height) {
		painter.fillRect(QRect(gutter, y, qMax(0, viewportWidth - gutter), height),
			cursorLineColor);
	};

	// Фон блока под курсором — самый нижний слой: остальные подсветки и
	// текст рисуются поверх него.
	const auto paintBlockLine = [&painter, &blockColor, &model, gutter, viewportWidth](
		int line, int y, int height) {
		if (model.blockHighlightStart < 0
			|| line < model.blockHighlightStart
			|| line > model.blockHighlightEnd) {
			return;
		}
		painter.fillRect(QRect(gutter, y, qMax(0, viewportWidth - gutter), height),
			blockColor);
	};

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
				paintBlockLine(line, y, visualHeight);
				if (cursorLine) {
					paintCursorLine(y, visualHeight);
				}
				if (firstVisual && model.foldGutterOffset > 0 && model.lineNumbers) {
					gutterLabels.append(qMakePair(
						QRectF(0, y, qMax(0, model.markStripLeft - 8), visualHeight),
						QString::number(line + 1)));
				}
				if (firstVisual && marker.valid) {
					foldButtons.append(qMakePair(
						QRectF(model.foldGutterOffset, y,
							model.foldGutterWidth, visualHeight), marker));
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
				// Отметка курсора видна и без фокуса: строка остаётся той,
				// куда вернётся ввод, когда редактор снова его получит.
				for (const PagedTextCaret& caret : model.carets) {
					if (caret.line == line) {
						addMark(0, y, visualHeight, model.foldTheme.cursorMark());
						break;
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

			paintBlockLine(line, y, visualHeight);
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
						// Отметка вхождения выделенного слова: средняя линия полосы.
						addMark(1, y, visualHeight, model.foldTheme.tokenMark());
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
				// Отметка найденного совпадения: правая линия полосы.
				addMark(2, y, visualHeight, model.foldTheme.searchMark());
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

			// Отметка курсора ставится на ту экранную строку, где нарисована
			// каретка: при переносе строк у одной логической строки их
			// несколько, и отметка не должна занимать всю группу.
			for (const PagedTextCaret& caret : model.carets) {
				if (caret.line != line || caret.column < segmentStart) {
					continue;
				}
				const bool atSegmentEnd = caret.column == segmentEnd
					&& visual + 1 == visualCount;
				if (caret.column >= segmentEnd && !atSegmentEnd) {
					continue;
				}
				addMark(0, y, visualHeight, model.foldTheme.cursorMark());
				break;
			}

			// Кнопки и номер относятся к первой экранной строке. Сбрасываем
			// firstVisual в любом случае, иначе при скрытых номерах кнопка
			// повторилась бы на каждой строке переноса.
			if (firstVisual) {
				if (marker.valid) {
					foldButtons.append(qMakePair(
						QRectF(model.foldGutterOffset, y,
							model.foldGutterWidth, visualHeight),
						marker));
				}
				if (model.foldGutterOffset > 0 && model.lineNumbers) {
					gutterLabels.append(qMakePair(
						QRectF(0, y, qMax(0, model.markStripLeft - 8), visualHeight),
						QString::number(line + 1)));
				}
				firstVisual = false;
			}

			y += visualHeight;
		}
	}

	painter.restore();

	// Отметки строк в полосе: курсоры, вхождения выделенного слова и
	// найденные совпадения. Рисуются после текста, но до номеров строк и
	// кнопок блоков, чтобы не попасть под их подложку.
	for (const PagedMarkRow& mark : markRows) {
		painter.fillRect(QRect(mark.x, mark.y, mark.width, mark.height),
			mark.color);
	}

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
	// Рисуются поверх gutter и текста, поэтому подложка скрывает то, что под
	// ними, а сами кнопки не занимают место в раскладке.
	if (model.foldGutterWidth > 0) {
		const int half = model.foldGutterWidth / 2;
		const FoldTheme& theme = model.foldTheme;
		// Кнопка — не просто глиф: рамка и подложка отделяют её от номера
		// строки и текста, поверх которых она нарисована. Цвета приходят из
		// темы, поэтому свёрнутый блок и закрывающий блок заметны.
		const auto paintButton = [&painter](const QRectF& rect, const QColor& glyph,
			const QColor& background, const QColor& border, qreal width,
			const QString& text) {
			painter.fillRect(rect, background);
			painter.setPen(QPen(border, width));
			painter.drawRoundedRect(rect.adjusted(1, 1, -1, -1), 3, 3);
			painter.setPen(glyph);
			painter.drawText(rect, Qt::AlignCenter, text);
		};

		for (const auto& button : foldButtons) {
			const PagedFoldMarker& marker = button.second;
			const QRectF area = button.first;
			const QRectF collapseRect(area.left() + half, area.top(),
				area.width() - half, area.height());
			if (marker.folded) {
				// У свёрнутого блока остаются обе кнопки: меню для открытия
				// в отдельном редакторе и «развернуть» справа.
				if (marker.start) {
					paintButton(QRectF(area.left(), area.top(), half, area.height()),
						theme.startGlyph(), theme.buttonBackground(),
						theme.startBorder(), 1, QStringLiteral("⋯"));
				}
				paintButton(collapseRect, theme.foldedGlyph(),
					theme.foldedBackground(), theme.foldedBorder(), 2,
					QStringLiteral("▸"));
				continue;
			}

			if (marker.start) {
				paintButton(QRectF(area.left(), area.top(), half, area.height()),
					theme.startGlyph(), theme.buttonBackground(),
					theme.startBorder(), 1, QStringLiteral("⋯"));
			}

			if (marker.end && !marker.start) {
				// Кнопка на закрывающем блоке выделяется цветом и рамкой.
				paintButton(collapseRect, theme.endGlyph(),
					theme.buttonBackground(), theme.endBorder(), 2,
					QStringLiteral("▴"));
			}
			else {
				paintButton(collapseRect, theme.glyph(),
					theme.buttonBackground(), theme.buttonBorder(), 1,
					QStringLiteral("▾"));
			}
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
