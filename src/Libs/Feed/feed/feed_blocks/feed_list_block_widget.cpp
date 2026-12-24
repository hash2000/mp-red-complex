#include "Libs/Feed/feed/feed_blocks/feed_list_block_widget.h"

#include <QFontMetrics>
#include <QResizeEvent>
#include <QTreeWidget>

namespace Feed {

ListBlockWidget::ListBlockWidget(const Markdown::Block& block,
	const Markdown::ListBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	tree = new QTreeWidget(this);
	tree->setObjectName(QStringLiteral("FeedListTree"));
	tree->setHeaderHidden(true);
	tree->setRootIsDecorated(true);
	tree->setFrameShape(QFrame::NoFrame);
	tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
	tree->setSelectionMode(QAbstractItemView::NoSelection);
	tree->setFocusPolicy(Qt::NoFocus);
	tree->setIndentation(16);
	tree->setWordWrap(true);
	tree->setUniformRowHeights(false);
	tree->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	// Фон дерева прозрачный: список лежит в карточке своего цвета, и
	// собственный прямоугольник сломал бы оформление.
	tree->setStyleSheet(QStringLiteral(
		"QTreeWidget#FeedListTree { background:transparent;"
		" color:%1; border:none; }"
		"QTreeWidget#FeedListTree::item { background:transparent;"
		" padding:0; }")
		.arg(context.theme.text.name()));
	if (context.theme.textFont.pointSizeF() > 0) {
		tree->setFont(context.theme.textFont);
	}

	buildItems();
	// По умолчанию видно всё: свёрнутая по умолчанию ветка скрыла бы часть
	// содержимого.
	tree->expandAll();
	// Свёрнутая ветка меняет высоту списка при той же ширине: без сигнала
	// карточка оставила бы под списком пустое место.
	const auto heightChanged = [this] {
		const int height = measure(qMax(1, width()));
		tree->setGeometry(0, kBlockMargin, width(), height);
		notifyHeightChanged();
	};
	connect(tree, &QTreeWidget::itemExpanded, this, heightChanged);
	connect(tree, &QTreeWidget::itemCollapsed, this, heightChanged);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

int ListBlockWidget::heightForWidth(int width) const {
	// Высота строк зависит от ширины (перенос текста), поэтому раскладка
	// пересчитывается под запрошенную ширину: без этого дерево с нулевой
	// шириной отдаёт высоту одной строки.
	return measure(qMax(1, width));
}

QTreeWidget* ListBlockWidget::treeWidget() const {
	return tree;
}

void ListBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	const int height = measure(qMax(1, width()));
	tree->setGeometry(0, kBlockMargin, width(), height);
}

int ListBlockWidget::entryHeight(const QTreeWidgetItem* item,
	int available) const {
	const QFontMetrics metrics(tree->font());
	int chrome = tree->indentation() * (depthOf(item) + 1) + 8;
	if (item->childCount() > 0) {
		// Место под стрелку раскрытия ветки.
		chrome += tree->indentation();
	}
	if (item->flags() & Qt::ItemIsUserCheckable) {
		chrome += 20;
	}

	const int textWidth = qMax(20, available - chrome);
	const QRect bounds = metrics.boundingRect(QRect(0, 0, textWidth, 1 << 20),
		Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, item->text(0));
	return qMax(metrics.height() + 4, bounds.height() + 4);
}

int ListBlockWidget::depthOf(const QTreeWidgetItem* item) {
	int depth = 0;
	for (auto* parent = item->parent(); parent != nullptr;
		parent = parent->parent()) {
		depth++;
	}
	return depth;
}

int ListBlockWidget::measure(int width) const {
	auto* self = const_cast<ListBlockWidget*>(this);
	int total = 0;
	for (int index = 0; index < self->tree->topLevelItemCount(); index++) {
		total += self->measureItem(self->tree->topLevelItem(index), width);
	}

	// Колонка занимает всю ширину блока: иначе текст переносится по ширине
	// подсказки, а не по ширине карточки.
	self->tree->setColumnWidth(0, qMax(20, width - 4));
	return qMax(1, total) + 2 * kBlockMargin;
}

int ListBlockWidget::measureItem(QTreeWidgetItem* item, int width) const {
	const int height = entryHeight(item, width);
	// Высота задаётся нашей формулой: `QTreeWidget` иначе считает её по
	// своему содержимому и вышла бы за границы блока. Ноль вместо минус
	// единицы в ширине — иначе подсказка недействительна и Qt её игнорирует.
	item->setSizeHint(0, QSize(0, height));
	if (!item->isExpanded()) {
		return height;
	}

	int total = height;
	for (int index = 0; index < item->childCount(); index++) {
		total += measureItem(item->child(index), width);
	}
	return total;
}

QString ListBlockWidget::entryText(const Markdown::ListEntry& entry) const {
	// Текст пункта: маркер списка остаётся в тексте, поэтому нумерация и
	// вложенность читаются и без отдельных виджетов-маркеров.
	QString prefix;
	if (entry.checkable) {
		prefix = entry.checked
			? QStringLiteral("☑") : QStringLiteral("☐");
	}
	else if (entry.ordered) {
		prefix = QStringLiteral("%1.").arg(entry.number);
	}
	else {
		prefix = QStringLiteral("•");
	}

	QString text;
	for (const auto& run : entry.runs) {
		text += run.stickerId.isEmpty()
			? run.text : QStringLiteral(":%1:").arg(run.stickerId);
	}
	return QStringLiteral("%1  %2").arg(prefix, text);
}

void ListBlockWidget::buildItems() {
	const BlockContext& ctx = context();
	QVector<QTreeWidgetItem*> parents;
	for (const auto& entry : content.entries) {
		// Уровень ограничен глубиной уже собранных веток: список с дыркой в
		// нумерации не должен ссылаться на несуществующего родителя.
		const int level = qBound(0, entry.level, parents.size());
		parents.resize(level);

		auto* item = new QTreeWidgetItem();
		item->setText(0, entryText(entry));
		if (ctx.theme.textFont.pointSizeF() > 0) {
			item->setFont(0, ctx.theme.textFont);
		}
		item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
		item->setData(0, Qt::UserRole, entry.level);

		if (entry.checkable) {
			// Флажок чек-листа: изменение видно сразу, но ничего не
			// сохраняет — правка пунктов в планах.
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(0, entry.checked ? Qt::Checked : Qt::Unchecked);
		}

		if (level == 0 || parents.isEmpty()) {
			tree->addTopLevelItem(item);
		}
		else {
			parents.last()->addChild(item);
		}

		parents.append(item);
	}
}

} // namespace Feed
