#include "Content/CollabModule/chat/chat_feed_view.h"

#include "Content/CollabModule/chat/chat_entry_builder.h"
#include "Libs/Feed/model/feed_model.h"

#include <QSet>

namespace {

/// Достать сообщение из записи ленты.
///
/// Хранилище кладёт сообщение в данные записи: сама лента о чате не знает, а
/// вид чата разбирает эти данные в карточки по текущей теме.
std::optional<CollabChatMessage> messageOf(const Feed::Entry& entry) {
	if (!entry.data.canConvert<CollabChatMessage>()) {
		return std::nullopt;
	}

	return entry.data.value<CollabChatMessage>();
}

} // namespace

class ChatFeedView::Private {
public:
	ChatFeedView* q = nullptr;
	ChatTheme theme;
	Feed::Model* model = nullptr;
	QString ownAuthor;
	/// Идентификаторы уже показанных записей: по ним видно, что именно
	/// добавилось при подгрузке и что нужно снять при ограничении глубины.
	QSet<QString> renderedIds;

	void applyBlockContext();
	void rebuildAll();
	void appendMissing();
	void prependMissing();
	Feed::Entry toEntry(const Feed::Entry& entry) const;
};

Feed::Entry ChatFeedView::Private::toEntry(const Feed::Entry& entry) const {
	const auto message = messageOf(entry);
	if (!message) {
		return entry;
	}

	const auto* format = q->blockContext().format;
	if (!format) {
		return entry;
	}

	const bool own = message->own
		|| (!ownAuthor.isEmpty() && message->author == ownAuthor);
	Feed::Entry built = CollabChat::buildEntry(*message, entry.sequence, theme,
		own, *format);
	// Выравнивание и доля ширины уже заданы сборщиком; идентификатор записи
	// оставляем исходным, чтобы модель и вид говорили об одной записи.
	built.id = entry.id;
	return built;
}

void ChatFeedView::Private::applyBlockContext() {
	Feed::BlockContext context = q->blockContext();
	// Блоки содержимого оформляет общая лента, но цвета берёт из чата: у
	// документа чата может быть свой фон.
	context.theme = theme.feedTheme();
	q->setBlockContext(context);
}

void ChatFeedView::Private::rebuildAll() {
	renderedIds.clear();
	q->clearEntries();
	if (!model) {
		return;
	}

	QVector<Feed::Entry> built;
	const auto& entries = model->entries();
	built.reserve(entries.size());
	for (const auto& entry : entries) {
		const Feed::Entry converted = toEntry(entry);
		renderedIds.insert(converted.id);
		built.append(converted);
	}
	q->setEntries(built);
}

void ChatFeedView::Private::appendMissing() {
	if (!model) {
		return;
	}

	// Новые записи — хвост модели; уже показанные пропускаем, чтобы не
	// продублировать их после перечитывания истории.
	QVector<Feed::Entry> fresh;
	const auto& entries = model->entries();
	for (const auto& entry : entries) {
		if (renderedIds.contains(entry.id)) {
			continue;
		}
		const Feed::Entry converted = toEntry(entry);
		renderedIds.insert(converted.id);
		fresh.append(converted);
	}

	if (!fresh.isEmpty()) {
		// Пачка целиком: раскладка пересчитывается один раз, а не на каждой
		// записи.
		q->appendEntries(fresh);
	}
}

void ChatFeedView::Private::prependMissing() {
	if (!model) {
		return;
	}

	// Подгруженные старые записи стоят в начале модели; их порядок должен
	// сохраниться, поэтому собираем префикс и добавляем его пачкой.
	QVector<Feed::Entry> fresh;
	const auto& entries = model->entries();
	for (const auto& entry : entries) {
		if (renderedIds.contains(entry.id)) {
			break;
		}
		const Feed::Entry converted = toEntry(entry);
		renderedIds.insert(converted.id);
		fresh.append(converted);
	}

	if (!fresh.isEmpty()) {
		q->prependEntries(fresh);
	}
}

ChatFeedView::ChatFeedView(QWidget* parent)
	: Feed::View(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("ChatFeedView"));
	// История прижата к строке ввода: новые сообщения внизу, а пока их мало,
	// они не висят в пустоте сверху.
	setContentAlignment(Qt::AlignBottom);
	setContentMargins(QMargins(12, 8, 12, 8));

	// Долистали до самого верха — просим у модели историю глубже. Пока
	// пользователь не ушёл в старые сообщения, запросов нет.
	connect(this, &Feed::View::reachedStart, this, [this] {
		if (!d->model || !d->model->hasOlder() || d->model->isLoading()) {
			return;
		}
		emit olderRequested();
	});
}

ChatFeedView::~ChatFeedView() = default;

void ChatFeedView::setTheme(const ChatTheme& theme) {
	d->theme = theme;
	d->applyBlockContext();
	if (d->model) {
		d->rebuildAll();
		scrollToEnd();
	}
}

const ChatTheme& ChatFeedView::theme() const {
	return d->theme;
}

void ChatFeedView::setModel(Feed::Model* model) {
	if (d->model == model) {
		return;
	}

	if (d->model) {
		disconnect(d->model, nullptr, this, nullptr);
	}

	d->model = model;
	if (!model) {
		d->renderedIds.clear();
		clearEntries();
		return;
	}

	connect(model, &Feed::Model::reset, this, [this] {
		d->rebuildAll();
		// Перечитанная история приходит уже с конца: показываем её целиком.
		scrollToEnd();
	});
	connect(model, &Feed::Model::olderLoaded, this, [this](int) {
		// Старые записи добавились в начало: лента сохраняет видимую позицию
		// сама, пользователь остаётся на том же сообщении.
		d->prependMissing();
	});
	connect(model, &Feed::Model::appended, this, [this](const Feed::Entry&) {
		d->appendMissing();
		// Своё сообщение только что отправили — оно должно быть видно.
		scrollToEnd();
	});
	connect(model, &Feed::Model::updated, this, [this](const QString&) {
		d->rebuildAll();
	});
	connect(model, &Feed::Model::removed, this, [this](const QString&) {
		d->rebuildAll();
	});
	connect(model, &Feed::Model::trimmed, this, [this](int removed) {
		if (removed <= 0) {
			return;
		}
		// Ограничение глубины сняло самые старые записи модели. Сверху ленты
		// снимаем столько же, чтобы список и модель не разошлись.
		const int excess = count() - (d->model ? d->model->count() : 0);
		if (excess <= 0) {
			return;
		}
		removeFirstEntries(excess);
		d->renderedIds.clear();
		if (d->model) {
			for (const auto& entry : d->model->entries()) {
				d->renderedIds.insert(entry.id);
			}
		}
	});

	d->applyBlockContext();
	d->rebuildAll();
	scrollToEnd();
}

Feed::Model* ChatFeedView::model() const {
	return d->model;
}

void ChatFeedView::setOwnAuthor(const QString& author) {
	if (d->ownAuthor == author) {
		return;
	}

	d->ownAuthor = author;
	if (d->model) {
		d->rebuildAll();
		scrollToEnd();
	}
}

QString ChatFeedView::ownAuthor() const {
	return d->ownAuthor;
}
