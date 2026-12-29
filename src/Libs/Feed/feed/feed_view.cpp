#include "Libs/Feed/feed/feed_view.h"

#include <QMouseEvent>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTimer>
#include <QWheelEvent>

namespace Feed {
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

class View::Private {
public:
	View* q = nullptr;
	BlockContext context;
	QVector<Entry> entries;
	QVector<EntryWidget*> widgets;
	/// Содержимое прокручивается целиком: записи лежат в нём подряд.
	QWidget* content = nullptr;
	Qt::Alignment alignment = Qt::AlignTop;
	QMargins margins{ 8, 8, 8, 8 };
	int contentHeight = 0;
	bool placing = false;
	bool placeAgain = false;
	bool relayoutScheduled = false;
	/// Лента держится за конец: так ведёт себя чат, пока пользователь сам не
	/// отлистнёт вверх. Признак переживает пересчёт раскладки и смену
	/// размера области, чего не скажет мгновенная проверка полосы.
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
	/// Ширина записи с учётом её доли от ширины области.
	int entryWidthFor(int available, int index) const;
	/// Промежуток между записями: он же расстояние между карточками темы.
	int spacing() const;
};

int View::Private::spacing() const {
	return qMax(0, context.theme.cardSpacing);
}

void View::Private::rebuild() {
	for (auto* widget : widgets) {
		widget->deleteLater();
	}
	widgets.clear();

	if (!content) {
		// Содержимое живёт в области прокрутки: события мыши и колеса
		// приходят через неё, иначе лента не реагирует на колесо.
		content = new QWidget(q->viewport());
	}
	for (const auto& entry : entries) {
		auto* widget = new EntryWidget(entry, context, content);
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

int View::Private::entryWidthFor(int available, int index) const {
	if (index >= entries.size()) {
		return available;
	}

	const qreal ratio = entries.at(index).widthRatio;
	if (ratio >= 1.0) {
		return available;
	}

	return qMax(1, qRound(available * qBound(0.05, ratio, 1.0)));
}

void View::Private::scheduleRelayout() {
	// Отложенный проход: настоящие размеры области и виджетов появляются
	// только после того, как родительская раскладка всё расставит, а высоты
	// блоков (плод индексации кода, кадров gif) — ещё позже. Без такого
	// прохода лента может остаться с высотой, посчитанной по нулевой ширине,
	// пока пользователь не прокрутит колесо.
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

void View::Private::placeWidgets() {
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

void View::Private::placeOnce() {
	if (!content) {
		return;
	}

	// Прокрутка до пересчёта: если лента стояла в конце, после пересчёта она
	// должна остаться в конце. Без этого смена высоты (новый шрифт, анимация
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
		const int height = widgets.at(index)->heightForWidth(
			entryWidthFor(width, index));
		heights.append(height);
		totalHeight += height;
	}
	if (widgets.size() > 1) {
		totalHeight += (widgets.size() - 1) * spacing();
	}

	// Выравнивание по низу прижимает содержимое к строке ввода: так ведёт
	// себя лента чата, пока записей мало.
	int y = margins.top();
	if (alignment & Qt::AlignBottom) {
		y = qMax(margins.top(), q->viewport()->height() - margins.bottom()
			- totalHeight);
	}

	for (int index = 0; index < widgets.size(); index++) {
		auto* widget = widgets.at(index);
		const int entryWidth = entryWidthFor(width, index);
		// Своё сообщение прижато вправо, чужое — влево: так разговор
		// читается как диалог.
		int x = margins.left();
		if (index < entries.size() && (entries.at(index).alignment & Qt::AlignRight)) {
			x += width - entryWidth;
		}
		else if (index < entries.size()
			&& (entries.at(index).alignment & Qt::AlignHCenter)) {
			x += (width - entryWidth) / 2;
		}
		widget->setGeometry(x, y, entryWidth, heights.at(index));
		widget->placeParts(entryWidth);
		y += heights.at(index) + spacing();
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

void View::Private::updateScrollBars() {
	auto* vertical = q->verticalScrollBar();
	const int viewportHeight = q->viewport()->height();
	vertical->setRange(0, qMax(0, contentHeight - viewportHeight));
	vertical->setPageStep(qMax(1, viewportHeight));
	vertical->setSingleStep(qMax(1, q->fontMetrics().height()));

	q->horizontalScrollBar()->setRange(0, 0);
}

View::View(QWidget* parent)
	: QAbstractScrollArea(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("FeedView"));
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

View::~View() = default;

void View::setBlockContext(const BlockContext& context) {
	d->context = context;
	d->rebuild();
}

const BlockContext& View::blockContext() const {
	return d->context;
}

void View::setEntries(const QVector<Entry>& entries) {
	d->entries = entries;
	d->rebuild();
}

void View::appendEntry(const Entry& entry) {
	appendEntries({ entry });
}

void View::appendEntries(const QVector<Entry>& entries) {
	if (entries.isEmpty()) {
		return;
	}

	// Новая запись не должна утаскивать прокрутку: если пользователь читает
	// старые сообщения, он остаётся на месте.
	const bool atEnd = d->pinnedToEnd || isAtEnd();

	if (!d->content) {
		d->content = new QWidget(viewport());
	}

	// Раскладка пересчитывается один раз на всю пачку: построчная вставка
	// перебирала бы весь список на каждой записи.
	for (const auto& entry : entries) {
		d->entries.append(entry);
		auto* widget = new EntryWidget(entry, d->context, d->content);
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

bool View::isAtEnd() const {
	// Прокрутки может не быть вовсе (содержимое помещается в область): тогда
	// нулевое значение — это уже конец, и новые записи должны быть видны.
	return verticalScrollBar()->value()
		>= verticalScrollBar()->maximum() - kEdgeTolerance;
}

bool View::isPinnedToEnd() const {
	return d->pinnedToEnd;
}

void View::prependEntry(const Entry& entry) {
	prependEntries({ entry });
}

void View::prependEntries(const QVector<Entry>& entries) {
	if (entries.isEmpty()) {
		return;
	}

	// Высоту до вставки берём из раскладки: после вставки прокрутка
	// сдвигается ровно на прирост содержимого, и пользователь остаётся на
	// том же сообщении, хотя оно уехало вниз.
	const int previous = verticalScrollBar()->value();
	const int previousHeight = d->contentHeight;

	d->entries = entries + d->entries;
	d->rebuild();

	verticalScrollBar()->setValue(previous + qMax(0, d->contentHeight - previousHeight));
}

void View::removeFirstEntries(int count) {
	if (count <= 0 || d->entries.isEmpty()) {
		return;
	}

	const int previous = verticalScrollBar()->value();
	const int previousHeight = d->contentHeight;
	const int removed = qMin(count, d->entries.size());

	d->entries.remove(0, removed);
	d->rebuild();

	// Удаление сверху уменьшает содержимое: прокрутка опускается на ту же
	// величину, чтобы видимая часть не прыгала.
	verticalScrollBar()->setValue(qMax(0, previous
		- qMax(0, previousHeight - d->contentHeight)));
}

void View::removeEntry(const QString& id) {
	for (int index = 0; index < d->entries.size(); index++) {
		if (d->entries.at(index).id != id) {
			continue;
		}

		d->entries.removeAt(index);
		if (index < d->widgets.size()) {
			d->widgets.at(index)->deleteLater();
			d->widgets.removeAt(index);
		}
		d->placeWidgets();
		return;
	}
}

void View::clearEntries() {
	d->entries.clear();
	d->rebuild();
}

int View::count() const {
	return d->entries.size();
}

QVector<Entry> View::entries() const {
	return d->entries;
}

bool View::containsEntry(const QString& id) const {
	for (const auto& entry : d->entries) {
		if (entry.id == id) {
			return true;
		}
	}

	return false;
}

void View::setContentAlignment(Qt::Alignment alignment) {
	d->alignment = alignment;
	d->placeWidgets();
}

Qt::Alignment View::contentAlignment() const {
	return d->alignment;
}

void View::setContentMargins(const QMargins& margins) {
	d->margins = margins;
	d->placeWidgets();
}

QMargins View::contentMargins() const {
	return d->margins;
}

void View::scrollToStart() {
	d->pinnedToEnd = false;
	verticalScrollBar()->setValue(verticalScrollBar()->minimum());
}

int View::contentHeight() const {
	return d->contentHeight;
}

void View::scrollToEnd() {
	d->pinnedToEnd = true;
	verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void View::resizeEvent(QResizeEvent* event) {
	QAbstractScrollArea::resizeEvent(event);
	// Ширина и высота области изменились: пересчёт даёт полосе прокрутки
	// реальный диапазон, без этого колесо крутило нулевую прокрутку.
	d->relayoutPasses = 0;
	d->placeWidgets();
}

void View::showEvent(QShowEvent* event) {
	QAbstractScrollArea::showEvent(event);
	// До первого показа геометрия области нулевая: после него раскладку
	// надо пересчитать, иначе содержимое останется высотой с пустоту.
	d->placeWidgets();
	// Высоты блоков (индексация кода, кадры gif, таблицы) уточняются уже
	// после показа: без отложенного прохода лента открывалась с высоким
	// ползунком и обрезанными карточками.
	d->scheduleRelayout();
}

void View::scrollContentsBy(int dx, int dy) {
	Q_UNUSED(dx);
	Q_UNUSED(dy);
	// Базовая реализация прокручивает пиксели области, а записи — это
	// виджеты-дети: они сдвинулись бы дважды. Нам нужен только сдвиг
	// содержимого, а перерисовку Qt сделает сам.
	if (d->content) {
		d->content->move(0, -verticalScrollBar()->value());
	}
}

void View::mouseDoubleClickEvent(QMouseEvent* event) {
	QAbstractScrollArea::mouseDoubleClickEvent(event);
	const QPoint position = event->position().toPoint()
		+ QPoint(0, verticalScrollBar()->value());
	for (const auto* widget : d->widgets) {
		if (widget->geometry().contains(position)) {
			emit entryActivated(widget->id());
			return;
		}
	}
}

void View::wheelEvent(QWheelEvent* event) {
	// Колесо прокручивает ленту; блоки внутри (редактор кода, дерево списка)
	// забирают событие себе и до ленты не доходят.
	scrollByWheelEvent(event);
}

bool View::viewportEvent(QEvent* event) {
	// Содержимое лежит в области прокрутки, а QAbstractScrollArea отдаёт
	// колесо себе из viewportEvent: без этого обработчика лента стоит.
	if (event->type() == QEvent::Wheel) {
		scrollByWheelEvent(static_cast<QWheelEvent*>(event));
		return true;
	}

	// Появившаяся полоса прокрутки сужает область, и текст переносится
	// иначе — высоты записей меняются. resizeEvent сюда не приходит: он
	// есть только у самой ленты, а область меняет сама Qt при показе полосы.
	if (event->type() == QEvent::Resize) {
		d->scheduleRelayout();
	}

	return QAbstractScrollArea::viewportEvent(event);
}

void View::scrollByWheelEvent(QWheelEvent* event) {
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

void View::relayout() {
	d->placeWidgets();
}

} // namespace Feed
