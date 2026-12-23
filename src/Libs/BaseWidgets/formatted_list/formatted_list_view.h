#pragma once
#include "Libs/BaseWidgets/formatted_list/formatted_blocks.h"
#include "Libs/BaseWidgets/formatted_list/formatted_block_widget.h"

#include <QAbstractScrollArea>
#include <QColor>
#include <QString>
#include <QVariant>
#include <QVector>

#include <memory>

class QShowEvent;
class QWheelEvent;

/// Оформление элемента списка: заливка, рамка и цветная полоса по краю.
///
/// Список общий и о смысле цвета ничего не знает: цвет задаёт потребитель
/// (у чата — автор сообщения). Невалидный цвет означает «не рисовать», а
/// `stripeEdges` выбирает стороны, по которым идёт полоса-подчёркивание.
struct FormattedListItemStyle {
	QColor background;
	QColor border;
	int borderWidth = 0;
	/// Стороны, по которым рисуется рамка. Пусто — рамка обводит элемент
	/// целиком; `Qt::BottomEdge` даёт только линию-разделитель снизу, как
	/// у шапки карточки.
	Qt::Edges borderEdges;
	QColor stripe;
	Qt::Edges stripeEdges;
	int stripeWidth = 0;
	/// Скругление углов заливки и рамки.
	int radius = 0;
	/// Внутренний отступ содержимого от края элемента.
	int padding = 0;

	/// Рисовать ли что-нибудь вообще.
	bool isEmpty() const {
		return !background.isValid() && !border.isValid() && !stripe.isValid()
			&& padding == 0;
	}
};

/// Элемент форматированного списка.
///
/// Элемент — это вертикальная последовательность блоков (таблица, картинка,
/// текст, заголовок, список, блок кода) и необязательная шапка с заголовком и
/// подписью. Шапку задаёт потребитель: списку всё равно, что это — автор
/// сообщения, имя файла или заголовок записи.
struct FormattedListItem {
	QString id;
	QString title;
	QString subtitle;
	QVector<FormattedBlocks::Block> blocks;
	/// Данные потребителя: список их не разбирает и возвращает как есть.
	QVariant data;
	/// Выравнивание элемента по горизонтали. Qt::AlignRight прижимает
	/// элемент вправо — так выглядят свои сообщения в чате.
	Qt::Alignment alignment = Qt::AlignLeft;
	/// Доля ширины области, которую занимает элемент (1.0 — всю ширину).
	/// Меньше единицы — пузырь сообщения не растягивается на всю строку.
	qreal widthRatio = 1.0;
	/// Оформление элемента: заливка, рамка и полоса по краю.
	FormattedListItemStyle style;
	/// Оформление шапки: рисуется поверх элемента и обрезается его
	/// скруглением. Нужно, чтобы шапка (автор и время) отличалась от тела
	/// записи собственным акцентом или линией. Шапка рисуется только при
	/// наличии заголовка или подписи.
	FormattedListItemStyle headerStyle;
	/// Шапка в одну строку: сначала подпись (время), затем заголовок
	/// (автор). Два столбца читаются ровно, а подпись получает общую
	/// фиксированную ширину.
	bool headerInline = false;
	/// Внутренний отступ шапки. Шапка рисуется плашкой от края до края
	/// элемента, поэтому свой отступ ей нужен отдельно от отступа тела.
	int headerPadding = 0;
	/// Минимальная ширина подписи в знаках: время в шапке чата всегда одной
	/// ширины, чтобы ники выстраивались в ровный столбец.
	int subtitleMinChars = 0;
	/// Цвета шапки. Невалидный — цвет темы по умолчанию: список не знает,
	/// что за смысл у цвета, его задаёт потребитель.
	QColor titleColor;
	QColor subtitleColor;
};

/// Список отформатированных элементов.
///
/// Виджет общий: он умеет показать произвольную последовательность элементов,
/// прокручивать её и сообщать о достижении концов. Конкретные списки (история
/// чата, журнал, лента) наследуются и добавляют своё поведение.
///
/// Раскладка ручная, без QLayout: у элементов переменная высота, зависящая от
/// ширины (перенос строк в тексте и блоках кода), а у QLayout такая высота
/// считается нестабильно.
class FormattedListView : public QAbstractScrollArea {
	Q_OBJECT
public:
	explicit FormattedListView(QWidget* parent = nullptr);
	~FormattedListView() override;

	/// Контекст блоков: тема, подсветка, поставщик стикеров.
	void setBlockContext(const FormattedBlockContext& context);
	const FormattedBlockContext& blockContext() const;

	/// Заменить все элементы.
	void setItems(const QVector<FormattedListItem>& items);
	/// Добавить элемент в конец (новые элементы ниже остальных).
	void appendItem(const FormattedListItem& item);
	/// Добавить пачку элементов в конец. Раскладка пересчитывается один раз:
	/// построчная вставка пересчитывала бы весь список на каждом элементе.
	void appendItems(const QVector<FormattedListItem>& items);
	/// Добавить элемент в начало (новые элементы выше остальных).
	void prependItem(const FormattedListItem& item);
	/// Добавить пачку элементов в начало, сохранив видимую позицию.
	/// Используется подгрузкой истории: пользователь остаётся на том же
	/// сообщении, а старые добавляются выше.
	void prependItems(const QVector<FormattedListItem>& items);
	/// Удалить несколько первых элементов (ограничение глубины списка).
	void removeFirstItems(int count);
	/// Удалить элемент по идентификатору.
	void removeItem(const QString& id);
	void clearItems();

	int count() const;
	QVector<FormattedListItem> items() const;
	bool containsItem(const QString& id) const;

	/// Выравнивание содержимого по вертикали, когда оно короче области:
	/// Qt::AlignTop — обычный список, Qt::AlignBottom — история чата, где
	/// новые элементы прижаты к строке ввода.
	void setContentAlignment(Qt::Alignment alignment);
	Qt::Alignment contentAlignment() const;

	/// Отступ содержимого от краёв области.
	void setContentMargins(const QMargins& margins);
	QMargins contentMargins() const;

	void scrollToStart();
	void scrollToEnd();
	/// Прокрутка стоит в конце (у самого нового элемента) прямо сейчас.
	bool isAtEnd() const;
	/// Список держится за конец: новые элементы не должны утаскивать его
	/// вверх. Признак меняется прокруткой пользователя и переживает
	/// пересчёт раскладки и смену размера области.
	bool isPinnedToEnd() const;

	/// Высота всего содержимого при текущей ширине (для внешней раскладки).
	int contentHeight() const;

signals:
	/// Прокрутка дошла до самого старого элемента (начало списка).
	void reachedStart();
	/// Прокрутка дошла до самого нового элемента (конец списка).
	void reachedEnd();
	/// Элемент выбран или активирован (двойной щелчок).
	void itemActivated(const QString& id);

protected:
	void resizeEvent(QResizeEvent* event) override;
	void scrollContentsBy(int dx, int dy) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	/// Колесо над содержимым обрабатывается здесь: элементы списка лежат
	/// в области прокрутки, и событие приходит именно её путём.
	bool viewportEvent(QEvent* event) override;
	void showEvent(QShowEvent* event) override;

	/// Пересчитать раскладку после изменения ширины или состава.
	void relayout();
private:
	void scrollByWheelEvent(QWheelEvent* event);
	class Private;
	std::unique_ptr<Private> d;
};
