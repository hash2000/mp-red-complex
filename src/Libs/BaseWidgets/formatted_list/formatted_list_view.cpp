#include "Libs/BaseWidgets/formatted_list/formatted_list_view.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {

/// Порог, при котором прокрутка считается дошедшей до края: у края остаётся
/// неразличимый глазом зазор, и сигнал не теряется.
constexpr int kEdgeTolerance = 8;

/// Сколько подряд отложенных пересчётов раскладки допускается.
///
/// Каждый проход уточняет высоты, а показ полосы сужает область и меняет
/// переносы: несколько проходов нужны, бесконечная цепочка — нет.
constexpr int kMaxRelayoutPasses = 4;

} // namespace

/// Один элемент списка: необязательная шапка и блоки друг под другом.
///
/// Раскладка ручная: высота каждого блока зависит от ширины, а QLayout такую
/// зависимость через несколько уровней вложенности считает нестабильно.
class FormattedListItemWidget : public QWidget {
public:
	FormattedListItemWidget(const FormattedListItem& item,
		const FormattedBlockContext& context, QWidget* parent)
		: QWidget(parent)
		, id(item.id)
		, spacing(context.theme.blockSpacing)
		, style(item.style)
		, headerStyle(item.headerStyle)
		, padding(qMax(0, item.style.padding)) {
		if (!item.title.isEmpty() || !item.subtitle.isEmpty()) {
			auto* header = new QWidget(this);
			header->setObjectName(QStringLiteral("FormattedListItemHeader"));
			// Шапка растягивается на всю ширину элемента: её плашка идёт от
			// края до края, а отступ внутри даёт выравнивание с текстом.
			const int headerPadding = qMax(0, item.headerPadding);

			// Порядок подписей задаёт потребитель: у чата сначала время, затем
			// автор, поэтому шапка в строку, а не в столбик.
			if (item.headerInline) {
				auto* layout = new QHBoxLayout(header);
				layout->setContentsMargins(headerPadding, headerPadding,
					headerPadding, headerPadding);
				layout->setSpacing(6);
				if (!item.subtitle.isEmpty()) {
					auto* time = createLabel(item.subtitle, true, context, header);
					if (item.subtitleColor.isValid()) {
						time->setStyleSheet(QStringLiteral("color:%1;")
							.arg(item.subtitleColor.name()));
					}
					// Ширина столбца времени общая: подпись занимает место даже
					// при коротком тексте, и ник не съезжает влево.
					if (item.subtitleMinChars > 0) {
						time->setMinimumWidth(time->fontMetrics().averageCharWidth()
							* item.subtitleMinChars);
					}
					layout->addWidget(time);
				}
				if (!item.title.isEmpty()) {
					auto* author = createLabel(item.title, false, context, header);
					if (item.titleColor.isValid()) {
						author->setStyleSheet(QStringLiteral("color:%1;")
							.arg(item.titleColor.name()));
					}
					layout->addWidget(author);
				}
				layout->addStretch(1);
			}
			else {
				auto* layout = new QVBoxLayout(header);
				layout->setContentsMargins(headerPadding, headerPadding,
					headerPadding, headerPadding);
				layout->setSpacing(0);
				if (!item.title.isEmpty()) {
					auto* author = createLabel(item.title, false, context, header);
					if (item.titleColor.isValid()) {
						author->setStyleSheet(QStringLiteral("color:%1;")
							.arg(item.titleColor.name()));
					}
					layout->addWidget(author);
				}
				if (!item.subtitle.isEmpty()) {
					auto* time = createLabel(item.subtitle, true, context, header);
					if (item.subtitleColor.isValid()) {
						time->setStyleSheet(QStringLiteral("color:%1;")
							.arg(item.subtitleColor.name()));
					}
					layout->addWidget(time);
				}
			}

			headerWidget = header;
			parts.append(header);
		}

		for (const auto& block : item.blocks) {
			if (auto* widget = createFormattedBlockWidget(block, context, this)) {
				// Блок сам сообщает, когда его высота при той же ширине
				// изменилась: индексация кода завершилась, таблица разложила
				// строки, пришёл первый кадр gif.
				connect(widget, &FormattedBlockWidget::contentHeightChanged,
					this, [this] {
						if (heightChanged) {
							heightChanged();
						}
					});
				parts.append(widget);
			}
		}

		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	}

	/// Вызывается, когда высота элемента изменилась без смены ширины.
	std::function<void()> heightChanged;

	/// Высота элемента при заданной ширине: сумма высот частей и промежутков.
	///
	/// Ширина части своя: шапка идёт от края до края, тело — с отступом.
	/// Иначе высокий заголовок h1 в шапке не совпал бы по высоте с текстом.
	int heightForWidth(int width) const override {
		const int inner = qMax(1, width - 2 * padding);
		int total = 0;
		for (const auto* part : parts) {
			total += partHeight(part, part == headerWidget ? width : inner);
			total += spacing;
		}
		if (!parts.isEmpty()) {
			total -= spacing;
		}
		return qMax(1, total + 2 * padding);
	}

	/// Прямоугольник шапки в координатах элемента: нужен и раскладке, и
	/// отрисовке оформления шапки.
	///
	/// Шапка идёт от края до края карточки: она читается как верхняя часть
	/// карточки, а не как отдельная плитка внутри неё.
	QRect headerRect() const {
		if (headerWidget == nullptr) {
			return {};
		}

		return QRect(0, 0, width(), headerWidget->geometry().bottom() + 1);
	}

	void placeParts(int width) {
		const int inner = qMax(1, width - 2 * padding);
		int y = padding;
		for (auto* part : parts) {
			const bool isHeader = part == headerWidget;
			const int partWidth = isHeader ? width : inner;
			const int height = partHeight(part, partWidth);
			part->setGeometry(isHeader ? 0 : padding, y, partWidth, height);
			y += height + spacing;
		}
	}

	QString id;

protected:
	void paintEvent(QPaintEvent* event) override {
		Q_UNUSED(event);
		if (style.isEmpty() && headerStyle.isEmpty()) {
			return;
		}

		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);
		const qreal radius = qMax(0, style.radius);

		// Карточка целиком: фон, рамка и полосы по краям.
		paintBox(painter, QRectF(rect()), style);

		if (!headerStyle.isEmpty() && headerWidget != nullptr) {
			// Шапка рисуется в своих границах и обрезается скруглением
			// карточки: иначе линия шапки вылезала бы за углы.
			QPainterPath clip;
			clip.addRoundedRect(QRectF(rect()), radius, radius);
			painter.save();
			painter.setClipPath(clip);
			paintBox(painter, QRectF(headerRect()), headerStyle);
			painter.restore();
		}
	}

private:
	/// Нарисовать заливку, рамку и полосы стиля в заданном прямоугольнике.
	static void paintBox(QPainter& painter, QRectF box,
		const FormattedListItemStyle& style) {
		box = box.adjusted(0.5, 0.5, -0.5, -0.5);
		const qreal radius = qMax(0, style.radius);

		if (style.background.isValid()) {
			painter.setPen(Qt::NoPen);
			painter.setBrush(style.background);
			painter.drawRoundedRect(box, radius, radius);
		}
		if (style.border.isValid() && style.borderWidth > 0) {
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(style.border, style.borderWidth));
			if (style.borderEdges == Qt::Edges()) {
				painter.drawRoundedRect(box.adjusted(style.borderWidth / 2.0,
					style.borderWidth / 2.0, -style.borderWidth / 2.0,
					-style.borderWidth / 2.0), radius, radius);
			}
			else {
				// Линии только по выбранным сторонам: шапка карточки отделяется
				// от тела разделителем, а не собственной рамкой.
				const qreal offset = style.borderWidth / 2.0;
				if (style.borderEdges & Qt::TopEdge) {
					painter.drawLine(QPointF(box.left(), box.top() + offset),
						QPointF(box.right(), box.top() + offset));
				}
				if (style.borderEdges & Qt::BottomEdge) {
					painter.drawLine(QPointF(box.left(), box.bottom() - offset),
						QPointF(box.right(), box.bottom() - offset));
				}
				if (style.borderEdges & Qt::LeftEdge) {
					painter.drawLine(QPointF(box.left() + offset, box.top()),
						QPointF(box.left() + offset, box.bottom()));
				}
				if (style.borderEdges & Qt::RightEdge) {
					painter.drawLine(QPointF(box.right() - offset, box.top()),
						QPointF(box.right() - offset, box.bottom()));
				}
			}
		}
		if (!style.stripe.isValid() || style.stripeWidth <= 0
			|| style.stripeEdges == Qt::Edges()) {
			return;
		}

		painter.setPen(Qt::NoPen);
		painter.setBrush(style.stripe);
		const qreal w = style.stripeWidth;
		if (style.stripeEdges & Qt::LeftEdge) {
			painter.drawRoundedRect(QRectF(box.left(), box.top(), w,
				box.height()), radius, radius);
		}
		if (style.stripeEdges & Qt::RightEdge) {
			painter.drawRoundedRect(QRectF(box.right() - w, box.top(), w,
				box.height()), radius, radius);
		}
		if (style.stripeEdges & Qt::BottomEdge) {
			painter.drawRoundedRect(QRectF(box.left(), box.bottom() - w,
				box.width(), w), radius, radius);
		}
		if (style.stripeEdges & Qt::TopEdge) {
			painter.drawRoundedRect(QRectF(box.left(), box.top(), box.width(),
				w), radius, radius);
		}
	}

	static QLabel* createLabel(const QString& text, bool secondary,
		const FormattedBlockContext& context, QWidget* parent) {
		auto* label = new QLabel(text, parent);
		label->setObjectName(secondary
			? QStringLiteral("FormattedListItemSubtitle")
			: QStringLiteral("FormattedListItemTitle"));
		QFont font = context.theme.textFont;
		if (secondary) {
			font.setPointSizeF(qMax(6.0, font.pointSizeF() - 1.0));
		}
		else {
			font.setBold(true);
		}
		label->setFont(font);
		label->setTextInteractionFlags(Qt::TextSelectableByMouse);
		return label;
	}

	/// Шапка с подписями не имеет собственного heightForWidth: её высота —
	/// сумма строк текста, разложенного по ширине.
	static int partHeight(const QWidget* part, int width) {
		if (part->hasHeightForWidth()) {
			return part->heightForWidth(width);
		}

		const int hint = part->sizeHint().height();
		return qMax(1, hint > 0 ? hint : part->fontMetrics().height());
	}

	QVector<QWidget*> parts;
	QWidget* headerWidget = nullptr;
	int spacing = 6;
	FormattedListItemStyle style;
	FormattedListItemStyle headerStyle;
	int padding = 0;
};

class FormattedListView::Private {
public:
	FormattedListView* q = nullptr;
	FormattedBlockContext context;
	QVector<FormattedListItem> items;
	QVector<FormattedListItemWidget*> widgets;
	/// Содержимое прокручивается целиком: элементы лежат в нём подряд.
	QWidget* content = nullptr;
	Qt::Alignment alignment = Qt::AlignTop;
	QMargins margins{ 8, 8, 8, 8 };
	int contentHeight = 0;
	bool placing = false;
	bool placeAgain = false;
	bool relayoutScheduled = false;
	/// Список держится за конец: так ведёт себя история чата, пока
	/// пользователь сам не отлистнёт вверх. Признак переживает пересчёт
	/// раскладки и смену размера области, чего не скажет мгновенная
	/// проверка полосы.
	bool pinnedToEnd = true;
	/// Счётчик подряд идущих отложенных проходов: показ полосы сужает область
	/// и меняет переносы, это уточняет высоты пошагово, но не бесконечно.
	int relayoutPasses = 0;

	void rebuild();
	void placeWidgets();
	/// Пересчитать раскладку в конце текущего цикла событий.
	void scheduleRelayout();
	/// Один проход раскладки; повторные вызовы на время прохода гасятся.
	void placeOnce();
	void updateScrollBars();
	/// Ширина элемента с учётом его доли от ширины области.
	int itemWidthFor(int available, int index) const;
};

void FormattedListView::Private::rebuild() {
	for (auto* widget : widgets) {
		widget->deleteLater();
	}
	widgets.clear();

	if (!content) {
		// Содержимое живёт в области прокрутки: события мыши и колеса
		// приходят через неё, иначе список не реагирует на колесо.
		content = new QWidget(q->viewport());
	}
	for (const auto& item : items) {
		auto* widget = new FormattedListItemWidget(item, context, content);
		widget->heightChanged = [this] { scheduleRelayout(); };
		widget->show();
		widgets.append(widget);
	}

	placeWidgets();
	// После создания виджетов их настоящие высоты известны только когда Qt
	// закончит создание: достроить раскладку нужно отдельным проходом.
	relayoutPasses = 0;
	scheduleRelayout();
}

int FormattedListView::Private::itemWidthFor(int available, int index) const {
	if (index >= items.size()) {
		return available;
	}

	const qreal ratio = items.at(index).widthRatio;
	if (ratio >= 1.0) {
		return available;
	}

	return qMax(1, qRound(available * qBound(0.05, ratio, 1.0)));
}

void FormattedListView::Private::scheduleRelayout() {
	// Отложенный проход: настоящие размеры области и виджетов появляются
	// только после того, как родительская раскладка всё расставит, а высоты
	// блоков (плод индексации кода, кадров gif) — ещё позже. Без такого
	// прохода список может остаться с высотой, посчитанной по нулевой
	// ширине, пока пользователь не прокрутит колесо.
	if (relayoutScheduled || relayoutPasses >= kMaxRelayoutPasses) {
		return;
	}

	relayoutScheduled = true;
	QTimer::singleShot(0, q, [this] {
		relayoutScheduled = false;
		relayoutPasses++;
		placeWidgets();
	});
}

void FormattedListView::Private::placeWidgets() {
	if (!content) {
		return;
	}

	// Пересчёт идёт из обработчиков смены высоты содержимого, а установка
	// геометрии снова вызывает такой обработчик. Повторный проход нужен, но
	// вложенный изменил бы раскладку посреди прохода — поэтому он только
	// ставит отметку, а цикл здесь отрабатывает ещё раз.
	if (placing) {
		placeAgain = true;
		return;
	}

	placing = true;
	do {
		placeAgain = false;
		placeOnce();
	} while (placeAgain);
	placing = false;
}

void FormattedListView::Private::placeOnce() {
	if (!content) {
		return;
	}

	// Прокрутка до пересчёта: если список стоял в конце, после пересчёта он
	// должен остаться в конце. Без этого смена высоты (новый шрифт, анимация
	// gif, раскрытие дерева) оставляла полосу внизу, а содержимое сверху.
	auto* vertical = q->verticalScrollBar();
	const int previous = vertical->value();
	const bool wasAtEnd = pinnedToEnd
		|| previous >= vertical->maximum() - kEdgeTolerance;

	const int width = qMax(1, q->viewport()->width() - margins.left()
		- margins.right());

	QVector<int> heights;
	heights.reserve(widgets.size());
	int totalHeight = 0;
	for (int index = 0; index < widgets.size(); index++) {
		const int height = widgets.at(index)->heightForWidth(itemWidthFor(width, index));
		heights.append(height);
		totalHeight += height;
	}
	if (widgets.size() > 1) {
		totalHeight += (widgets.size() - 1) * context.theme.blockSpacing;
	}

	// Выравнивание по низу прижимает содержимое к строке ввода: так ведёт
	// себя история чата, пока сообщений мало.
	int y = margins.top();
	if (alignment & Qt::AlignBottom) {
		y = qMax(margins.top(), q->viewport()->height() - margins.bottom()
			- totalHeight);
	}

	for (int index = 0; index < widgets.size(); index++) {
		auto* widget = widgets.at(index);
		const int itemWidth = itemWidthFor(width, index);
		// Своё сообщение прижато вправо, чужое — влево: так разговор
		// читается как диалог.
		int x = margins.left();
		if (index < items.size() && (items.at(index).alignment & Qt::AlignRight)) {
			x += width - itemWidth;
		}
		else if (index < items.size() && (items.at(index).alignment & Qt::AlignHCenter)) {
			x += (width - itemWidth) / 2;
		}
		widget->setGeometry(x, y, itemWidth, heights.at(index));
		widget->placeParts(itemWidth);
		y += heights.at(index) + context.theme.blockSpacing;
	}

	const int previousHeight = contentHeight;
	contentHeight = qMax(totalHeight + margins.top() + margins.bottom(),
		q->viewport()->height());
	if (contentHeight == previousHeight) {
		// Раскладка устоялась: следующий всплеск смен высот (gif, загрузка
		// картинки, разворот дерева) снова получит свой запас проходов.
		relayoutPasses = 0;
	}
	// setGeometry сдвигает содержимое в (0, 0), забывая текущую прокрутку.
	// Поэтому диапазон обновляется первым, а смещение возвращается после —
	// иначе вид стоит на нуле, пока полоса показывает прежнее значение.
	content->setGeometry(0, 0, q->viewport()->width(), contentHeight);
	updateScrollBars();
	if (wasAtEnd) {
		vertical->setValue(vertical->maximum());
	}
	content->move(0, -vertical->value());
}

void FormattedListView::Private::updateScrollBars() {
	auto* vertical = q->verticalScrollBar();
	const int viewportHeight = q->viewport()->height();
	vertical->setRange(0, qMax(0, contentHeight - viewportHeight));
	vertical->setPageStep(qMax(1, viewportHeight));
	vertical->setSingleStep(qMax(1, q->fontMetrics().height()));

	q->horizontalScrollBar()->setRange(0, 0);
}

FormattedListView::FormattedListView(QWidget* parent)
	: QAbstractScrollArea(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("FormattedListView"));
	setFrameShape(QFrame::NoFrame);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	setFocusPolicy(Qt::StrongFocus);

	connect(verticalScrollBar(), &QScrollBar::valueChanged, this,
		[this](int value) {
			if (d->content) {
				d->content->move(0, -value);
			}

			const auto* vertical = verticalScrollBar();
			// Пользователь сам решил, где стоять: признак держания за конец
			// меняется только его прокруткой.
			d->pinnedToEnd = value >= vertical->maximum() - kEdgeTolerance;
			if (value <= vertical->minimum() + kEdgeTolerance) {
				emit reachedStart();
			}
			if (value >= vertical->maximum() - kEdgeTolerance) {
				emit reachedEnd();
			}
		});
}

FormattedListView::~FormattedListView() = default;

void FormattedListView::setBlockContext(const FormattedBlockContext& context) {
	d->context = context;
	d->rebuild();
}

const FormattedBlockContext& FormattedListView::blockContext() const {
	return d->context;
}

void FormattedListView::setItems(const QVector<FormattedListItem>& items) {
	d->items = items;
	d->rebuild();
}

void FormattedListView::appendItem(const FormattedListItem& item) {
	appendItems({ item });
}

void FormattedListView::appendItems(const QVector<FormattedListItem>& items) {
	if (items.isEmpty()) {
		return;
	}

	// Новый элемент не должен утаскивать прокрутку: если пользователь читает
	// старые сообщения, он остаётся на месте.
	const bool atEnd = d->pinnedToEnd || isAtEnd();

	if (!d->content) {
		d->content = new QWidget(viewport());
	}

	// Раскладка пересчитывается один раз на всю пачку: построчная вставка
	// перебирала бы весь список на каждом элементе.
	for (const auto& item : items) {
		d->items.append(item);
		auto* widget = new FormattedListItemWidget(item, d->context, d->content);
		widget->heightChanged = [this] { d->scheduleRelayout(); };
		widget->show();
		d->widgets.append(widget);
	}
	d->relayoutPasses = 0;
	d->placeWidgets();
	d->scheduleRelayout();

	if (atEnd) {
		scrollToEnd();
	}
}

bool FormattedListView::isAtEnd() const {
	// Прокрутки может не быть вовсе (содержимое помещается в область): тогда
	// нулевое значение — это уже конец, и новые элементы должны быть видны.
	return verticalScrollBar()->value()
		>= verticalScrollBar()->maximum() - kEdgeTolerance;
}

bool FormattedListView::isPinnedToEnd() const {
	return d->pinnedToEnd;
}

void FormattedListView::prependItem(const FormattedListItem& item) {
	prependItems({ item });
}

void FormattedListView::prependItems(const QVector<FormattedListItem>& items) {
	if (items.isEmpty()) {
		return;
	}

	// Высоту до вставки берём из раскладки: после вставки прокрутка
	// сдвигается ровно на прирост содержимого, и пользователь остаётся на
	// том же сообщении, хотя оно уехало вниз.
	const int previous = verticalScrollBar()->value();
	const int previousHeight = d->contentHeight;

	d->items = items + d->items;
	d->rebuild();

	verticalScrollBar()->setValue(previous + qMax(0, d->contentHeight - previousHeight));
}

void FormattedListView::removeFirstItems(int count) {
	if (count <= 0 || d->items.isEmpty()) {
		return;
	}

	const int previous = verticalScrollBar()->value();
	const int previousHeight = d->contentHeight;
	const int removed = qMin(count, d->items.size());

	d->items.remove(0, removed);
	d->rebuild();

	// Удаление сверху уменьшает содержимое: прокрутка опускается на ту же
	// величину, чтобы видимая часть не прыгала.
	verticalScrollBar()->setValue(qMax(0, previous - qMax(0, previousHeight - d->contentHeight)));
}

void FormattedListView::removeItem(const QString& id) {
	for (int index = 0; index < d->items.size(); index++) {
		if (d->items.at(index).id != id) {
			continue;
		}

		d->items.removeAt(index);
		if (index < d->widgets.size()) {
			d->widgets.at(index)->deleteLater();
			d->widgets.removeAt(index);
		}
		d->placeWidgets();
		return;
	}
}

void FormattedListView::clearItems() {
	d->items.clear();
	d->rebuild();
}

int FormattedListView::count() const {
	return d->items.size();
}

QVector<FormattedListItem> FormattedListView::items() const {
	return d->items;
}

bool FormattedListView::containsItem(const QString& id) const {
	for (const auto& item : d->items) {
		if (item.id == id) {
			return true;
		}
	}

	return false;
}

void FormattedListView::setContentAlignment(Qt::Alignment alignment) {
	d->alignment = alignment;
	d->placeWidgets();
}

Qt::Alignment FormattedListView::contentAlignment() const {
	return d->alignment;
}

void FormattedListView::setContentMargins(const QMargins& margins) {
	d->margins = margins;
	d->placeWidgets();
}

QMargins FormattedListView::contentMargins() const {
	return d->margins;
}

void FormattedListView::scrollToStart() {
	d->pinnedToEnd = false;
	verticalScrollBar()->setValue(verticalScrollBar()->minimum());
}

int FormattedListView::contentHeight() const {
	return d->contentHeight;
}

void FormattedListView::scrollToEnd() {
	d->pinnedToEnd = true;
	verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void FormattedListView::resizeEvent(QResizeEvent* event) {
	QAbstractScrollArea::resizeEvent(event);
	// Ширина и высота области изменились: пересчёт даёт полосе прокрутки
	// реальный диапазон, без этого колесо крутило нулевую прокрутку.
	d->relayoutPasses = 0;
	d->placeWidgets();
}

void FormattedListView::showEvent(QShowEvent* event) {
	QAbstractScrollArea::showEvent(event);
	// До первого показа геометрия области нулевая: после него раскладку
	// надо пересчитать, иначе содержимое останется высотой с пустоту.
	d->placeWidgets();
	// Высоты блоков (индексация кода, кадры gif, таблицы) уточняются уже
	// после показа: без отложенного прохода список открывался с высоким
	// ползунком и обрезанными карточками.
	d->scheduleRelayout();
}

void FormattedListView::scrollContentsBy(int dx, int dy) {
	Q_UNUSED(dx);
	Q_UNUSED(dy);
	// Базовая реализация прокручивает пиксели области, а элементы списка —
	// это виджеты-дети: они сдвинулись бы дважды. Нам нужен только сдвиг
	// содержимого, а перерисовку Qt сделает сам.
	if (d->content) {
		d->content->move(0, -verticalScrollBar()->value());
	}
}

void FormattedListView::mouseDoubleClickEvent(QMouseEvent* event) {
	QAbstractScrollArea::mouseDoubleClickEvent(event);
	const QPoint position = event->position().toPoint()
		+ QPoint(0, verticalScrollBar()->value());
	for (const auto* widget : d->widgets) {
		if (widget->geometry().contains(position)) {
			emit itemActivated(widget->id);
			return;
		}
	}
}

void FormattedListView::wheelEvent(QWheelEvent* event) {
	// Колесо прокручивает список; блоки внутри (редактор кода, дерево списка)
	// забирают событие себе и до списка не доходят.
	scrollByWheelEvent(event);
}

bool FormattedListView::viewportEvent(QEvent* event) {
	// Содержимое лежит в области прокрутки, а QAbstractScrollArea отдаёт
	// колесо себе из viewportEvent: без этого обработчика список стоит.
	if (event->type() == QEvent::Wheel) {
		scrollByWheelEvent(static_cast<QWheelEvent*>(event));
		return true;
	}

	// Появившаяся полоса прокрутки сужает область, и текст переносится
	// иначе — высоты элементов меняются. resizeEvent сюда не приходит: он
	// есть только у самого списка, а область меняет сама Qt при показе
	// полосы. Без пересчёта список оставался с высотами, посчитанными по
	// прежней (широкой) области: ползунок уезжал вниз, а карточки не были
	// видны, пока колесо не вызовет пересчёт.
	if (event->type() == QEvent::Resize) {
		d->scheduleRelayout();
	}

	return QAbstractScrollArea::viewportEvent(event);
}

void FormattedListView::scrollByWheelEvent(QWheelEvent* event) {
	auto* vertical = verticalScrollBar();
	int delta = event->angleDelta().y();
	if (delta == 0) {
		// Гладкая прокрутка тачпада приходит в пикселях.
		delta = qRound(event->pixelDelta().y() * 4.0);
	}
	if (delta != 0) {
		vertical->setValue(vertical->value() - delta / 2);
	}

	event->accept();
}

void FormattedListView::relayout() {
	d->placeWidgets();
}
