#include "Libs/CollabChat/chat/chat_history_view.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QLocale>

namespace {

/// Шапка элемента: автор и время сообщения.
QString formatSubtitle(const CollabChatMessage& message) {
	if (message.timestampMs <= 0) {
		return {};
	}

	const QDateTime moment = QDateTime::fromMSecsSinceEpoch(message.timestampMs);
	const QLocale locale;
	const QDate date = moment.date();
	const QDate today = QDate::currentDate();
	if (date == today) {
		return moment.time().toString(QStringLiteral("HH:mm"));
	}
	if (date == today.addDays(-1)) {
		return QStringLiteral("вчера %1").arg(
			moment.time().toString(QStringLiteral("HH:mm")));
	}

	return QStringLiteral("%1 %2").arg(locale.toString(date, QLocale::ShortFormat),
		moment.time().toString(QStringLiteral("HH:mm")));
}

QString displayAuthor(const CollabChatMessage& message) {
	return message.authorName.isEmpty() ? message.author : message.authorName;
}

} // namespace

class ChatHistoryView::Private {
public:
	ChatHistoryView* q = nullptr;
	ChatHistoryModel* model = nullptr;
	ChatTheme theme;
	QString ownAuthor;
	/// Сколько сообщений уже показано: по нему видно, что именно добавилось.
	int renderedCount = 0;
	QSet<QString> renderedIds;

	QVector<QString> connectionHolder;

	void rebuildAll();
	void appendRendered(int fromIndex);
	FormattedListItem toItem(const CollabChatEntry& entry) const;
	void applyBlockContext();
	/// Номер палитры участника: из сообщения, а если его нет — по автору.
	int participantColorIndex(const CollabChatMessage& message) const;
};

int ChatHistoryView::Private::participantColorIndex(
	const CollabChatMessage& message) const {
	if (message.color >= 0) {
		return message.color;
	}

	// Старое сообщение без номера цвета: участник выделяется по своему
	// устойчивому хешу — цвет не запрыгает между перерисовками.
	const QByteArray hash = QCryptographicHash::hash(message.author.toUtf8(),
		QCryptographicHash::Sha1);
	if (hash.size() < 2) {
		return 0;
	}

	return ((static_cast<quint8>(hash.at(0)) << 8)
		| static_cast<quint8>(hash.at(1))) % qMax(1, theme.participantColors.size());
}

FormattedListItem ChatHistoryView::Private::toItem(
	const CollabChatEntry& entry) const {
	FormattedListItem item;
	item.id = entry.message.id;
	item.title = displayAuthor(entry.message);
	item.subtitle = formatSubtitle(entry.message);
	item.blocks = entry.message.blocks;
	if (item.blocks.isEmpty() && !entry.message.text.isEmpty()) {
		item.blocks = FormattedBlocks::parseMarkdown(entry.message.text);
	}
	item.data = entry.sequence;

	const bool own = entry.message.own
		|| (!ownAuthor.isEmpty() && entry.message.author == ownAuthor);
	// Свои сообщения не сдвигаются от края: сдвиг отнимал ширину у текста.
	// Они отличаются подчёркиванием и цветом, а не положением.
	item.alignment = Qt::AlignLeft;
	item.widthRatio = theme.bubbleWidthRatio;

	// Шапка: сначала время, за ним ник. Время одной ширины у всех, поэтому
	// ники выстраиваются в ровный столбец и не налезают на дату.
	item.headerInline = true;
	item.subtitleMinChars = 5;
	item.subtitleColor = theme.timeText;

	const int colorIndex = participantColorIndex(entry.message);
	const QColor accent = own
		? theme.ownAccent : theme.participantColor(colorIndex);
	item.titleColor = accent;

	// Карточка прозрачна и обведена тонкой линией — она читается как часть
	// истории, а не как отдельная плашка. Заливку возвращает тема: либо
	// признаком `bubbleFilled` (тогда own/other), либо своим цветом.
	FormattedListItemStyle style;
	if (theme.bubbleBackground.isValid()) {
		style.background = theme.bubbleBackground;
	}
	else if (theme.bubbleFilled) {
		style.background = own ? theme.ownBubble : theme.otherBubble;
	}
	style.border = theme.bubbleBorder.isValid()
		? theme.bubbleBorder : theme.accent.darker(200);
	style.borderWidth = qMax(1, theme.bubbleBorderWidth);
	style.radius = 6;
	style.padding = theme.bubblePadding;
	item.style = style;

	// Шапка отделяется от тела тонкой линией снизу, а слева её держит
	// утолщённая полоса цвета автора: видно, кто пишет, не разглядывая ник.
	// Цвет и толщину обеих линий тема задаёт отдельно от рамки карточки.
	FormattedListItemStyle headerStyle;
	headerStyle.background = theme.headerBackground;
	headerStyle.border = theme.headerBorder.isValid()
		? theme.headerBorder : style.border;
	headerStyle.borderWidth = theme.headerBorderWidth;
	headerStyle.borderEdges = Qt::BottomEdge;
	headerStyle.stripe = accent;
	headerStyle.stripeWidth = theme.headerStripeWidth;
	headerStyle.stripeEdges = Qt::LeftEdge;
	item.headerStyle = headerStyle;
	item.headerPadding = theme.headerPadding;
	return item;
}

void ChatHistoryView::Private::rebuildAll() {
	renderedIds.clear();
	renderedCount = 0;
	q->clearItems();
	if (!model) {
		return;
	}

	appendRendered(0);
}

void ChatHistoryView::Private::appendRendered(int fromIndex) {
	if (!model) {
		return;
	}

	const auto& entries = model->entries();
	QVector<FormattedListItem> fresh;
	fresh.reserve(qMax(0, entries.size() - fromIndex));
	for (int index = qMax(0, fromIndex); index < entries.size(); index++) {
		const auto& entry = entries.at(index);
		if (renderedIds.contains(entry.message.id)) {
			continue;
		}
		renderedIds.insert(entry.message.id);
		fresh.append(toItem(entry));
	}

	if (fresh.isEmpty()) {
		renderedCount = entries.size();
		return;
	}

	// Пачка целиком: один пересчёт раскладки вместо одного на сообщение.
	q->appendItems(fresh);
	renderedCount = entries.size();
}

void ChatHistoryView::Private::applyBlockContext() {
	FormattedBlockContext context = q->blockContext();
	context.theme.background = theme.background;
	context.theme.accent = theme.accent;
	context.theme.blockSpacing = theme.bubbleSpacing;
	if (theme.textFont.pointSizeF() > 0) {
		context.theme.textFont = theme.textFont;
	}
	q->setBlockContext(context);
}

ChatHistoryView::ChatHistoryView(QWidget* parent)
	: FormattedListView(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("ChatHistoryView"));
	// История прижата к строке ввода: новые сообщения внизу, а пока их мало,
	// они не висят в пустоте сверху.
	setContentAlignment(Qt::AlignBottom);
	setContentMargins(QMargins(12, 8, 12, 8));

	// Долистали до самого верха — просим модель подгрузить историю глубже.
	connect(this, &FormattedListView::reachedStart, this, [this] {
		if (!d->model || !d->model->hasOlder() || d->model->isLoading()) {
			return;
		}
		emit olderRequested();
	});
}

ChatHistoryView::~ChatHistoryView() = default;

void ChatHistoryView::setTheme(const ChatTheme& theme) {
	d->theme = theme;
	d->applyBlockContext();
	if (d->model) {
		d->rebuildAll();
	}
}

const ChatTheme& ChatHistoryView::theme() const {
	return d->theme;
}

void ChatHistoryView::setModel(ChatHistoryModel* model) {
	if (d->model == model) {
		return;
	}

	if (d->model) {
		disconnect(d->model, nullptr, this, nullptr);
	}

	d->model = model;
	if (!model) {
		d->rebuildAll();
		return;
	}

	connect(model, &ChatHistoryModel::reset, this, [this] {
		d->rebuildAll();
		// Перечитанная история приходит уже с конца: показываем её целиком.
		scrollToEnd();
	});
	connect(model, &ChatHistoryModel::olderLoaded, this, [this](int) {
		// Модель добавила сообщения в начало — список достраивает начало сам
		// и сохраняет видимую позицию, поэтому rebuild не нужен.
		if (!d->model) {
			return;
		}
		QVector<FormattedListItem> fresh;
		const auto& entries = d->model->entries();
		for (int index = 0; index < entries.size()
			&& !d->renderedIds.contains(entries.at(index).message.id); index++) {
			d->renderedIds.insert(entries.at(index).message.id);
			fresh.append(d->toItem(entries.at(index)));
		}
		if (!fresh.isEmpty()) {
			prependItems(fresh);
		}
		d->renderedCount = entries.size();
	});
	connect(model, &ChatHistoryModel::messageAppended, this,
		[this](const CollabChatEntry& entry) {
			d->renderedIds.insert(entry.message.id);
			appendItem(d->toItem(entry));
			d->renderedCount = d->model ? d->model->count() : 0;
			// Сообщение всегда должно быть видно — его только что отправили.
			scrollToEnd();
		});
	connect(model, &ChatHistoryModel::messagesTrimmed, this, [this](int removed) {
		if (removed <= 0) {
			return;
		}
		// Глубина ограничена: снимаем те же сообщения сверху, что отбросила
		// модель. Список умеет удалить первые элементы без пересборки.
		Q_UNUSED(removed);
		d->renderedIds.clear();
		if (d->model) {
			for (const auto& entry : d->model->entries()) {
				d->renderedIds.insert(entry.message.id);
			}
		}
		const int excess = count() - (d->model ? d->model->count() : 0);
		if (excess <= 0) {
			return;
		}
		removeFirstItems(excess);
		d->renderedCount = d->model ? d->model->count() : 0;
	});

	d->rebuildAll();
	scrollToEnd();
}

ChatHistoryModel* ChatHistoryView::model() const {
	return d->model;
}

void ChatHistoryView::setOwnAuthor(const QString& author) {
	d->ownAuthor = author;
	if (d->model) {
		d->rebuildAll();
		scrollToEnd();
	}
}

QString ChatHistoryView::ownAuthor() const {
	return d->ownAuthor;
}
