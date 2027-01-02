#include "Libs/Feed/feed/feed_card_widget.h"

#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown.h"
#include "Libs/Feed/feed/feed_blocks/feed_attachment_group_widget.h"
#include "Libs/Feed/formats/feed_card_format.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace Feed {
namespace {

/// Подпись шапки: заголовок крупнее и жирный, подпись мельче и приглушённая.
QLabel* createLabel(const QString& text, bool secondary,
	const BlockContext& context, QWidget* parent) {
	auto* label = new QLabel(text, parent);
	label->setObjectName(secondary
		? QStringLiteral("FeedCardSubtitle") : QStringLiteral("FeedCardTitle"));
	QFont font = context.theme.textFont;
	if (secondary) {
		font.setPointSizeF(qMax(6.0, font.pointSizeF() - 1.0));
	}
	else {
		font.setBold(true);
	}
	label->setFont(font);
	// Подписи не выделяются сами: щелчок по шапке отдаёт фокус карточке,
	// и стандартное копирование забирает сообщение целиком.
	label->setTextInteractionFlags(Qt::NoTextInteraction);
	return label;
}

} // namespace

CardWidget::CardWidget(const Card& card, const BlockContext& context,
	QWidget* parent)
	: QWidget(parent)
	, card(card)
	, context(context)
	, spacing(context.theme.cardSpacing) {
	setObjectName(QStringLiteral("FeedCard"));
	if (!card.title.isEmpty() || !card.subtitle.isEmpty()) {
		header = new QWidget(this);
		header->setObjectName(QStringLiteral("FeedCardHeader"));

		// Порядок подписей задаёт потребитель: у чата сначала время, затем
		// автор, поэтому шапка бывает и в строку, и в столбик.
		if (card.titleInline) {
			auto* layout = new QHBoxLayout(header);
			layout->setContentsMargins(0, 0, 0, 0);
			layout->setSpacing(6);
			if (!card.subtitle.isEmpty()) {
				auto* subtitle = createLabel(card.subtitle, true, context, header);
				if (card.subtitleColor.isValid()) {
					subtitle->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.subtitleColor.name()));
				}
				// Ширина столбца подписи общая: ник не съезжает влево от
				// короткого времени.
				if (card.subtitleMinChars > 0) {
					subtitle->setMinimumWidth(subtitle->fontMetrics().averageCharWidth()
						* card.subtitleMinChars);
				}
				layout->addWidget(subtitle);
			}
			if (!card.title.isEmpty()) {
				auto* title = createLabel(card.title, false, context, header);
				if (card.titleColor.isValid()) {
					title->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.titleColor.name()));
				}
				layout->addWidget(title);
			}
			layout->addStretch(1);
		}
		else {
			auto* layout = new QVBoxLayout(header);
			layout->setContentsMargins(0, 0, 0, 0);
			layout->setSpacing(0);
			if (!card.title.isEmpty()) {
				auto* title = createLabel(card.title, false, context, header);
				if (card.titleColor.isValid()) {
					title->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.titleColor.name()));
				}
				layout->addWidget(title);
			}
			if (!card.subtitle.isEmpty()) {
				auto* subtitle = createLabel(card.subtitle, true, context, header);
				if (card.subtitleColor.isValid()) {
					subtitle->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.subtitleColor.name()));
				}
				layout->addWidget(subtitle);
			}
		}

		parts.append(header);
	}

	const auto appendWidget = [this](BlockWidget* widget) {
		if (!widget) {
			return;
		}
		// Блок сам сообщает, когда его высота при той же ширине изменилась.
		connect(widget, &BlockWidget::contentHeightChanged, this, [this] {
			if (heightChanged) {
				heightChanged();
			}
		});
		// Текст выделяется на уровне карточки: блок отдаёт только
		// позиции в своём тексте, а жест, копирование и меню — общие.
		if (widget->hasSelectableText()) {
			widget->installEventFilter(this);
			// Таблица и список держат мышью свой внутренний виджет:
			// фильтр вешается и на него, иначе жест не дошёл бы до
			// карточки.
			for (auto* target : widget->pointerTargets()) {
				target->installEventFilter(this);
			}
			textParts.append(widget);
		}
		parts.append(widget);
	};

	for (int index = 0; index < card.blocks.size();) {
		if (isAttachmentBlock(card.blocks.at(index))) {
			int end = index + 1;
			while (end < card.blocks.size()
				&& isAttachmentBlock(card.blocks.at(end))) {
				end++;
			}
			if (end - index >= 2) {
				const QVector<Markdown::Block> groupBlocks(
					card.blocks.begin() + index, card.blocks.begin() + end);
				appendWidget(new AttachmentGroupWidget(groupBlocks, context, this));
				index = end;
				continue;
			}
		}

		appendWidget(createBlockWidget(card.blocks.at(index), context, this));
		index++;
	}

	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setFocusPolicy(Qt::ClickFocus);
}

const QString& CardWidget::id() const {
	return card.id;
}

int CardWidget::heightForWidth(int width) const {
	if (parts.isEmpty()) {
		return qMax(1, card.style.padding.top() + card.style.padding.bottom());
	}

	const int inner = qMax(1, width - card.style.padding.left()
		- card.style.padding.right());
	int total = card.style.padding.top() + card.style.padding.bottom();
	for (const auto* part : parts) {
		total += partHeight(part, inner);
		total += spacing;
	}
	// Промежуток ставится между частями, а не после последней.
	total -= spacing;
	return qMax(1, total);
}

bool CardWidget::hasHeightForWidth() const {
	return true;
}

void CardWidget::placeParts(int width) {
	const int inner = qMax(1, width - card.style.padding.left()
		- card.style.padding.right());
	int y = card.style.padding.top();
	for (auto* part : parts) {
		const int height = partHeight(part, inner);
		part->setGeometry(card.style.padding.left(), y, inner, height);
		y += height + spacing;
	}
}

QRect CardWidget::contentRect() const {
	return QRect(card.style.padding.left(), card.style.padding.top(),
		qMax(0, width() - card.style.padding.left() - card.style.padding.right()),
		qMax(0, height() - card.style.padding.top() - card.style.padding.bottom()));
}

void CardWidget::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	if (card.style.isEmpty()) {
		return;
	}

	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	paintStyle(painter);
}

void CardWidget::paintStyle(QPainter& painter) const {
	const CardStyle& style = card.style;
	const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	const qreal radius = qMax(0, style.radius);

	if (style.background.isValid()) {
		painter.setPen(Qt::NoPen);
		painter.setBrush(style.background);
		painter.drawRoundedRect(box, radius, radius);
	}

	paintLines(painter, box, style);
}

void CardWidget::paintLines(QPainter& painter, const QRectF& box,
	const CardStyle& style) {
	// Линии смещены внутрь на половину толщины: иначе половина ширины
	// вышла бы за границу карточки и её срезало бы у края.
	const auto drawLine = [&painter, &box](const BorderLine& line, bool horizontal,
		bool atEnd) {
		if (!line.isVisible()) {
			return;
		}

		const qreal offset = line.width / 2.0;
		const qreal start = line.startInset;
		const qreal end = line.endInset;
		if (horizontal) {
			const qreal y = atEnd ? box.bottom() - offset : box.top() + offset;
			painter.drawLine(QPointF(box.left() + start, y),
				QPointF(box.right() - end, y));
			return;
		}

		const qreal x = atEnd ? box.right() - offset : box.left() + offset;
		painter.drawLine(QPointF(x, box.top() + start),
			QPointF(x, box.bottom() - end));
	};

	painter.setBrush(Qt::NoBrush);

	// Стиль линии приходит из темы: пунктир и точки читаются как разные
	// виды разделителей, не меняя толщину.
	const auto drawSide = [&painter, &drawLine](const BorderLine& line,
		bool horizontal, bool atEnd) {
		if (!line.isVisible()) {
			return;
		}

		painter.setPen(QPen(line.color, line.width, line.pen));
		drawLine(line, horizontal, atEnd);
	};

	drawSide(style.top, true, false);
	drawSide(style.bottom, true, true);
	drawSide(style.left, false, false);
	drawSide(style.right, false, true);
}

int CardWidget::partHeight(const QWidget* part, int width) {
	if (part->hasHeightForWidth()) {
		return qMax(1, part->heightForWidth(qMax(1, width)));
	}

	const int hint = part->sizeHint().height();
	return qMax(1, hint > 0 ? hint : part->fontMetrics().height());
}

int CardWidget::offsetOfBlock(int index) const {
	// Блоки в общем тексте разделены одним переводом строки: без него
	// соседние абзацы склеились бы при копировании.
	int offset = 0;
	for (int current = 0; current < index && current < textParts.size(); current++) {
		offset += textParts.at(current)->selectableText().size() + 1;
	}
	return offset;
}

int CardWidget::textLength() const {
	if (textParts.isEmpty()) {
		return 0;
	}

	return offsetOfBlock(textParts.size() - 1)
		+ textParts.last()->selectableText().size();
}

QString CardWidget::fullText() const {
	QStringList parts;
	for (const auto* block : textParts) {
		parts.append(block->selectableText());
	}

	return parts.join(QLatin1Char('\n'));
}

int CardWidget::offsetAt(const QPoint& point) const {
	if (textParts.isEmpty()) {
		return 0;
	}

	// Точка ищет свой блок по вертикали: блоки идут друг под другом, а
	// между ними могут стоять списки и картинки без выделяемого текста.
	for (int index = 0; index < textParts.size(); index++) {
		const auto* block = textParts.at(index);
		const QRect area = block->geometry();
		if (point.y() > area.bottom() && index + 1 < textParts.size()) {
			continue;
		}

		if (point.y() < area.top()) {
			// Выше блока: место в тексте — его начало, чтобы выделение
			// от верхнего края карточки шло с первой строки.
			return offsetOfBlock(index);
		}

		return offsetOfBlock(index)
			+ block->positionAt(point - area.topLeft());
	}

	return textLength();
}

void CardWidget::setSelection(int offset, bool extend) {
	const int bounded = qBound(0, offset, textLength());
	if (!extend || anchor < 0) {
		anchor = bounded;
	}

	active = bounded;
	applySelection();
}

void CardWidget::selectWordAt(int offset) {
	const auto range = wordRangeAt(offset);
	if (range.first < 0 || range.second <= range.first) {
		return;
	}

	// Первый двойной щелчок запоминает слово: протяжка потом расширяет
	// выделение от него, как в редакторе. Слово под курсором тянется в обе
	// стороны от исходного.
	if (!selecting || wordStart < 0) {
		wordStart = range.first;
		wordEnd = range.second;
	}

	anchor = qMin(wordStart, range.first);
	active = qMax(wordEnd, range.second);
	applySelection();
}

QPair<int, int> CardWidget::wordRangeAt(int offset) const {
	// Слово — непрерывная цепочка непробельных символов вокруг позиции.
	// Блоки разделены переводом строки, поэтому границы за край не выходят.
	const QString text = fullText();
	if (text.isEmpty()) {
		return { -1, -1 };
	}

	int position = qBound(0, offset, text.size() - 1);
	const auto isSpace = [](QChar symbol) { return symbol.isSpace(); };
	if (isSpace(text.at(position)) && position > 0) {
		position--;
	}

	int from = position;
	while (from > 0 && !isSpace(text.at(from - 1))) {
		from--;
	}
	int to = position;
	while (to < text.size() && !isSpace(text.at(to))) {
		to++;
	}

	return { from, to };
}

void CardWidget::applySelection() {
	const int from = qMin(anchor, active);
	const int to = qMax(anchor, active);
	for (int index = 0; index < textParts.size(); index++) {
		auto* block = textParts.at(index);
		const int blockFrom = offsetOfBlock(index);
		const int blockLength = block->selectableText().size();
		const int blockTo = blockFrom + blockLength;
		if (blockTo <= from || blockFrom >= to) {
			block->setSelectionRange(0, 0);
			continue;
		}

		// Блок рисует только свой кусок: карточка знает общий текст, а
		// раскладку внутри блока — он сам.
		block->setSelectionRange(qMax(from, blockFrom) - blockFrom,
			qMin(to, blockTo) - blockFrom);
	}
}

void CardWidget::clearSelection() {
	if (anchor < 0 && active < 0) {
		return;
	}

	anchor = -1;
	active = -1;
	selecting = false;
	selectingWords = false;
	for (auto* block : textParts) {
		block->setSelectionRange(0, 0);
	}
}

bool CardWidget::hasSelectedText() const {
	return anchor >= 0 && active >= 0 && anchor != active;
}

QString CardWidget::selectedText() const {
	if (!hasSelectedText()) {
		return QString();
	}

	const int from = qMin(anchor, active);
	const int to = qMax(anchor, active);
	QStringList parts;
	for (int index = 0; index < textParts.size(); index++) {
		auto* block = textParts.at(index);
		const int blockFrom = offsetOfBlock(index);
		const int blockTo = blockFrom + block->selectableText().size();
		if (blockTo <= from || blockFrom >= to) {
			continue;
		}

		parts.append(block->selectedText(qMax(from, blockFrom) - blockFrom,
			qMin(to, blockTo) - blockFrom));
	}

	return parts.join(QLatin1Char('\n'));
}

QString CardWidget::markdownText() const {
	// Шапка с заголовком в копию не входит: ник и время — не содержимое
	// карточки. Синтаксис сериализации выбирает формат карточки, а без
	// формата копируется простой текст блоков без разметки.
	return context.format
		? context.format->serializeBlocks(card.blocks)
		: Markdown::toPlainText(card.blocks);
}

void CardWidget::copyToClipboard() {
	const QString text = hasSelectedText() ? selectedText() : markdownText();
	if (text.isEmpty()) {
		return;
	}

	QApplication::clipboard()->setText(text);
}

void CardWidget::selectAll() {
	if (textParts.isEmpty()) {
		return;
	}

	anchor = 0;
	active = textLength();
	applySelection();
}

void CardWidget::mousePressEvent(QMouseEvent* event) {
	// Щелчок мимо блоков (по рамке, отступам, шапке) тоже берёт фокус:
	// иначе `Ctrl+C` после такого щелчка ушёл бы другому виджету.
	if (event->button() == Qt::LeftButton) {
		setFocus(Qt::MouseFocusReason);
		clearSelection();
	}

	QWidget::mousePressEvent(event);
}

void CardWidget::keyPressEvent(QKeyEvent* event) {
	// Стандартные сочетания копирования и выделения ведут себя как в
	// редакторе: меню и горячие клавиши делают одно и то же.
	if (event->matches(QKeySequence::Copy)) {
		copyToClipboard();
		event->accept();
		return;
	}
	if (event->matches(QKeySequence::SelectAll)) {
		selectAll();
		event->accept();
		return;
	}
	if (event->key() == Qt::Key_Escape && hasSelectedText()) {
		clearSelection();
		event->accept();
		return;
	}

	QWidget::keyPressEvent(event);
}

void CardWidget::contextMenuEvent(QContextMenuEvent* event) {
	showContextMenu(event->globalPos());
	event->accept();
}

void CardWidget::showContextMenu(const QPoint& globalPos) {
	QMenu menu(this);
	// Подписи переводятся явным контекстом: у карточки нет `Q_OBJECT`, и
	// `tr()` взял бы контекст `QObject` — перевод не нашёлся бы.
	QAction* copyAction = menu.addAction(
		QCoreApplication::translate("CardWidget", "Копировать"));
	// Без выделения копируется вся карточка: так проще забрать сообщение
	// целиком, не растягивая выделение на весь текст.
	copyAction->setEnabled(!card.blocks.isEmpty());
	QAction* selectAllAction = menu.addAction(
		QCoreApplication::translate("CardWidget", "Выделить всё"));
	selectAllAction->setEnabled(!textParts.isEmpty());

	const int standardCount = menu.actions().size();
	if (context.extendContextMenu) {
		context.extendContextMenu(&menu, card.data);
	}
	if (standardCount > 0 && menu.actions().size() > standardCount) {
		menu.insertSeparator(menu.actions().at(standardCount));
	}

	QAction* chosen = menu.exec(globalPos);
	if (chosen == copyAction) {
		copyToClipboard();
	}
	else if (chosen == selectAllAction) {
		selectAll();
	}
	else if (chosen && context.handleContextMenuAction) {
		context.handleContextMenuAction(chosen, card.data);
	}
}

bool CardWidget::eventFilter(QObject* watched, QEvent* event) {
	// Блоки с текстом сами не выделяют: жест мыши принадлежит карточке,
	// потому что карточка знает, как блоки стыкуются в единый текст. Жест
	// может прийти как от блока, так и от его внутреннего виджета (строки
	// таблицы, пункты списка).
	auto* watcher = static_cast<QWidget*>(watched);
	BlockWidget* block = nullptr;
	for (auto* candidate : textParts) {
		if (candidate == watcher
			|| candidate->pointerTargets().contains(watcher)) {
			block = candidate;
			break;
		}
	}
	if (block == nullptr) {
		return QWidget::eventFilter(watched, event);
	}

	// Точка события приходит в координатах того виджета, который поймал
	// событие (блок или его внутренний виджет), а `offsetAt` ждёт точку в
	// координатах карточки: она и раскладывает блоки по вертикали.
	const auto positionInCard = [this, watcher](QMouseEvent* mouse) {
		return watcher->mapTo(this, mouse->position().toPoint());
	};
	switch (event->type()) {
	case QEvent::MouseButtonPress: {
		auto* mouse = static_cast<QMouseEvent*>(event);
		if (mouse->button() != Qt::LeftButton) {
			return QWidget::eventFilter(watched, event);
		}

		// Нажатие на флажок чек-листа или стрелку раскрытия ветки — не
		// выделение: блок сам решает, его ли это точка, и элемент
		// продолжает работать как обычно.
		const QPoint local = mouse->position().toPoint();
		const QPoint blockPoint = watcher == block
			? local : watcher->mapTo(block, local);
		if (!block->acceptsPointerPress(blockPoint)) {
			return QWidget::eventFilter(watched, event);
		}

		selecting = true;
		selectingWords = false;
		// Фокус забирает карточка: блоки с текстом сами фокус не берут,
		// а без него не работают `Ctrl+C` и `Ctrl+A`.
		setFocus(Qt::MouseFocusReason);
		setSelection(offsetAt(positionInCard(mouse)), false);
		return true;
	}
	case QEvent::MouseButtonDblClick: {
		auto* mouse = static_cast<QMouseEvent*>(event);
		if (mouse->button() != Qt::LeftButton) {
			return QWidget::eventFilter(watched, event);
		}

		// Двойной щелчок берёт слово целиком — как в редакторе; в таблице и
		// списке слово — весь пункт, потому что там текст построчный.
		selecting = true;
		selectingWords = true;
		wordStart = -1;
		wordEnd = -1;
		selectWordAt(offsetAt(positionInCard(mouse)));
		return true;
	}
	case QEvent::MouseMove: {
		if (!selecting) {
			return QWidget::eventFilter(watched, event);
		}

		auto* mouse = static_cast<QMouseEvent*>(event);
		const int position = offsetAt(positionInCard(mouse));
		if (selectingWords) {
			// Протяжка после двойного щелчка расширяет выделение словами.
			selectWordAt(position);
			return true;
		}

		setSelection(position, true);
		return true;
	}
	case QEvent::MouseButtonRelease: {
		selecting = false;
		selectingWords = false;
		wordStart = -1;
		wordEnd = -1;
		return QWidget::eventFilter(watched, event);
	}
	case QEvent::ContextMenu: {
		const auto* context = static_cast<QContextMenuEvent*>(event);
		showContextMenu(context->globalPos());
		return true;
	}
	default:
		break;
	}

	return QWidget::eventFilter(watched, event);
}

} // namespace Feed
