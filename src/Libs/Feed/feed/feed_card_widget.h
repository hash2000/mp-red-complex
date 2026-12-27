#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"
#include "Libs/Feed/feed/feed_types.h"

#include <QPair>
#include <QString>
#include <QWidget>

#include <functional>

class QContextMenuEvent;
class QKeyEvent;
class QMouseEvent;

namespace Feed {

/// Одна карточка ленты, отрисованная Qt-виджетами.
///
/// Карточка состоит из необязательной шапки (заголовок и подпись) и блоков
/// содержимого друг под другом. Два и более соседних вложения (картинки,
/// видео, файлы) отображаются одной группой `AttachmentGroupWidget`.
/// Высота считается по содержимому при заданной
/// ширине: текст переносится, код индексируется, картинка подгоняется.
///
/// Оформление (заливка, четыре линии рамки, отступы, скругление) приходит
/// снаружи в `Card::style`, поэтому карточка не решает, как ей выглядеть.
///
/// Текст карточки выделяется как в редакторе: жест мыши, `Ctrl+C`, `Ctrl+A`
/// и контекстное меню ведёт карточка, а блок с текстом отдаёт только позиции
/// в своём тексте. Так выделение работает и там, где текст рисуется вручную,
/// без полноценного `QTextEdit`.
class CardWidget : public QWidget {
public:
	CardWidget(const Card& card, const BlockContext& context,
		QWidget* parent = nullptr);

	/// Идентификатор карточки: по нему лента находит карточку в раскладке.
	const QString& id() const;

	/// Вызывается, когда высота изменилась без смены ширины.
	std::function<void()> heightChanged;

	int heightForWidth(int width) const override;
	bool hasHeightForWidth() const override;

	/// Расставить части карточки по заданной ширине.
	void placeParts(int width);

	/// Прямоугольник шапки в координатах карточки: по нему видно, где
	/// кончается шапка и начинается содержимое.
	QRect contentRect() const;

	/// Снять выделение текста внутри карточки.
	void clearSelection();

	/// Есть ли сейчас выделенный текст.
	bool hasSelectedText() const;

	/// Выделенный текст: блоки разделены переводом строки.
	QString selectedText() const;

	/// Содержимое карточки без шапки в формате карточки (`BlockContext::format`;
	/// без формата — простой текст без разметки). В этом виде карточка целиком
	/// уходит в буфер обмена, когда ничего не выделено.
	QString markdownText() const;

	/// Скопировать выделенное, а без выделения — всю карточку в формате карточки.
	void copyToClipboard();

protected:
	void paintEvent(QPaintEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void contextMenuEvent(QContextMenuEvent* event) override;
	/// Жест мыши приходит от блока с текстом: блок сам не выделяет.
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	void paintStyle(QPainter& painter) const;
	/// Нарисовать линии рамки стиля в границах карточки.
	static void paintLines(QPainter& painter, const QRectF& box,
		const CardStyle& style);
	static int partHeight(const QWidget* part, int width);

	/// Сколько символов общего текста карточки занимают блоки до этого.
	int offsetOfBlock(int index) const;
	/// Длина общего текста карточки: блоки разделены переводом строки.
	int textLength() const;
	/// Весь текст карточки одной строкой: по нему ищутся границы слова.
	QString fullText() const;
	/// Место точки в общем тексте карточки. Точка вне текста прижимается
	/// к началу первого или к концу последнего блока.
	int offsetAt(const QPoint& point) const;
	/// Запомнить место нажатия и растянуть выделение до точки.
	void setSelection(int offset, bool extend);
	/// Границы слова вокруг места: в них живёт двойной щелчок.
	QPair<int, int> wordRangeAt(int offset) const;
	void selectWordAt(int offset);
	/// Показать выделение блоков: границы переводятся в их координаты.
	void applySelection();
	void selectAll();
	void showContextMenu(const QPoint& globalPos);

	Card card;
	BlockContext context;
	int spacing = 6;
	QWidget* header = nullptr;
	/// Блоки содержимого идут подряд и не смешиваются с шапкой.
	QVector<QWidget*> parts;
	/// Блоки с выделяемым текстом: остальные в выделении не участвуют.
	QVector<BlockWidget*> textParts;
	/// Границы выделения в общем тексте карточки. Блоки разделены одним
	/// переводом строки, как их склеивает `selectedText()`.
	int anchor = -1;
	int active = -1;
	bool selecting = false;
	/// Выделение идёт словами: так тянется двойной щелчок.
	bool selectingWords = false;
	/// Слово, с которого началась протяжка после двойного щелчка.
	int wordStart = -1;
	int wordEnd = -1;
};

} // namespace Feed
