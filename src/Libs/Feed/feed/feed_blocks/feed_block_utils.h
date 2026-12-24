#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPair>
#include <QStringList>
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
		/// Подпись стикера для буфера обмена: картинки в текст не копируются,
		/// вместо них остаётся `:имя:`.
		QString label;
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

	/// Место стикера в тексте раскладки: для выделения и копирования.
	struct StickerMark {
		int position = 0;
		int length = 0;
		QString label;
	};
	QVector<StickerMark> stickerMarks;
};

/// Разложить абзац по ширине и запомнить места стикеров.
void layoutParagraph(ParagraphLayout& entry, const ParagraphContent& content,
	const QFont& font, int width);

/// Текст диапазона абзаца для буфера обмена.
/// Плейсхолдеры стикеров заменяются их подписями: в буфер попадает текст,
/// а не служебные символы.
QString paragraphTextRange(const ParagraphLayout& entry, int from, int to);

/// Прямоугольники выделения диапазона в координатах абзаца: по строке
/// на каждую задетую строку переноса.
QVector<QRectF> selectionRects(const ParagraphLayout& entry, int from, int to);

/// Блок с построчным содержимым (таблица, список) выделяется построчно:
/// строка — минимальная единица выделения, позиции считаются по её началу.
/// Хелперы ниже задают текст такого блока и перевод диапазона в строки.

/// Начало строки в общем тексте блока: строки разделены переводом строки.
int lineStart(const QStringList& lines, int line);

/// Длина общего текста блока: строки разделены переводом строки.
int linesLength(const QStringList& lines);

/// Границы задетых строк — первая и последняя включительно. Пустой
/// диапазон даёт `{0, -1}` (ни одной строки).
QPair<int, int> touchedLines(const QStringList& lines, int from, int to);

} // namespace Feed::detail
