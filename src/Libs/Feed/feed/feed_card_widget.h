#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"
#include "Libs/Feed/feed/feed_types.h"

#include <QString>
#include <QWidget>

#include <functional>

class QLabel;

namespace Feed {

/// Одна карточка ленты, отрисованная Qt-виджетами.
///
/// Карточка состоит из необязательной шапки (заголовок и подпись) и блоков
/// содержимого друг под другом. Высота считается по содержимому при заданной
/// ширине: текст переносится, код индексируется, картинка подгоняется.
///
/// Оформление (заливка, четыре линии рамки, отступы, скругление) приходит
/// снаружи в `Card::style`, поэтому карточка не решает, как ей выглядеть.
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

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	void paintStyle(QPainter& painter) const;
	/// Нарисовать линии рамки стиля в границах карточки.
	static void paintLines(QPainter& painter, const QRectF& box,
		const CardStyle& style);
	static int partHeight(const QWidget* part, int width);

	Card card;
	int spacing = 6;
	QWidget* header = nullptr;
	/// Блоки содержимого идут подряд и не смешиваются с шапкой.
	QVector<QWidget*> parts;
};

} // namespace Feed
