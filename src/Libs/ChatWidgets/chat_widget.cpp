#include "Libs/ChatWidgets/chat_widget.h"

#include "Libs/ChatWidgets/chat_feed_view.h"
#include "Libs/ChatWidgets/chat_input.h"
#include "Libs/Feed/formats/markdown/markdown_card_format.h"
#include "Libs/Feed/model/feed_model.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

class ChatWidget::Private {
public:
	ChatWidget* q = nullptr;
	Feed::Model* model = nullptr;
	ChatFeedView* history = nullptr;
	ChatInput* input = nullptr;
	QWidget* editBar = nullptr;
	QLabel* editLabel = nullptr;
	bool editMode = false;
	QString ownAuthor;
	/// Формат карточек чата по умолчанию: им разбираются сообщения и
	/// сериализуется содержимое при копировании.
	Feed::MarkdownCardFormat cardFormat;
	Feed::BlockContext context;
	ChatTheme theme;
	ChatFeatures features;

	void applyTheme();
};

void ChatWidget::Private::applyTheme() {
	if (!history || !input) {
		return;
	}

	history->setTheme(theme);
	input->setTheme(theme);
	q->setStyleSheet(QStringLiteral("#ChatWidgetRoot { background:%1; }")
		.arg(theme.background.name()));
}

ChatWidget::ChatWidget(QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("ChatWidgetRoot"));

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	// История занимает всё свободное место, строка ввода прижата к низу и
	// растёт вместе с текстом.
	d->history = new ChatFeedView(this);
	layout->addWidget(d->history, 1);

	d->editBar = new QWidget(this);
	d->editBar->setObjectName(QStringLiteral("ChatEditBar"));
	auto* editLayout = new QHBoxLayout(d->editBar);
	editLayout->setContentsMargins(8, 4, 8, 4);
	d->editLabel = new QLabel(tr("Редактирование сообщения"), d->editBar);
	d->editLabel->setObjectName(QStringLiteral("ChatEditLabel"));
	editLayout->addWidget(d->editLabel, 1);
	auto* cancelEdit = new QPushButton(tr("Отмена"), d->editBar);
	cancelEdit->setObjectName(QStringLiteral("ChatCancelEditButton"));
	connect(cancelEdit, &QPushButton::clicked, this,
		&ChatWidget::cancelEditRequested);
	editLayout->addWidget(cancelEdit);
	d->editBar->hide();
	layout->addWidget(d->editBar, 0);

	d->input = new ChatInput(this);
	layout->addWidget(d->input, 0);

	connect(d->input, &ChatInput::submitRequested, this, &ChatWidget::submit);
	connect(d->input, &ChatInput::stickerSendRequested, this,
		&ChatWidget::stickerSubmitted);
	connect(d->input, &ChatInput::editRequested, this,
		[this](const QString& text) {
			if (d->features.externalEditor) {
				emit editRequested(text);
			}
		});
	connect(d->history, &ChatFeedView::olderRequested, this,
		&ChatWidget::olderRequested);
	connect(d->input, &ChatInput::heightChanged, this, [this](int) {
		// Поле ввода выросло: окно не должно прыгать, но документу нужно
		// знать, что предпочтительная высота изменилась.
		updateGeometry();
	});

	d->context.format = &d->cardFormat;
	d->history->setBlockContext(d->context);
	d->applyTheme();
}

ChatWidget::~ChatWidget() = default;

void ChatWidget::setModel(Feed::Model* model) {
	if (d->model == model) {
		return;
	}

	if (d->model) {
		disconnect(d->model, nullptr, this, nullptr);
	}

	d->model = model;
	d->history->setModel(model);
	if (!model) {
		return;
	}

	// Подгрузку вглубь запускает прокрутка ленты, а модель отвечает за неё:
	// виджет только озвучивает результат наружу.
	connect(d->history, &ChatFeedView::olderRequested, this, [this] {
		if (d->model && d->model->loadOlder()) {
			return;
		}
		emit olderRequested();
	});
	connect(model, &Feed::Model::statusMessage, this,
		&ChatWidget::statusMessage);
}

Feed::Model* ChatWidget::model() const {
	return d->model;
}

void ChatWidget::setTheme(const ChatTheme& theme) {
	d->theme = theme;
	d->applyTheme();
}

const ChatTheme& ChatWidget::theme() const {
	return d->theme;
}

void ChatWidget::setOwnAuthor(const QString& author) {
	d->ownAuthor = author;
	d->history->setOwnAuthor(author);
}

QString ChatWidget::ownAuthor() const {
	return d->ownAuthor;
}

void ChatWidget::setLanguageService(const LanguageService* service) {
	// Подсветка нужна и вводу (markdown), и блокам кода в истории.
	d->input->setLanguageService(service);
	d->context.languages = service;
	d->history->setBlockContext(d->context);
}

void ChatWidget::setBlockContext(const Feed::BlockContext& context) {
	d->context = context;
	// Формат по умолчанию задаёт сам чат; внешний формат, если он передан,
	// сохраняется.
	if (!d->context.format) {
		d->context.format = &d->cardFormat;
	}
	d->history->setBlockContext(d->context);
}

const Feed::BlockContext& ChatWidget::blockContext() const {
	return d->context;
}

ChatInput* ChatWidget::inputWidget() const {
	return d->input;
}

void ChatWidget::setFeatures(const ChatFeatures& features) {
	d->features = features;
	d->input->setFeatures(features);
	if (!features.editDelete && d->editMode) {
		setEditMode(false);
	}
}

ChatFeatures ChatWidget::features() const {
	return d->features;
}

int ChatWidget::preferredHeight() const {
	return d->history->minimumHeight() + d->input->preferredHeight();
}

QString ChatWidget::inputText() const {
	return d->input->text();
}

void ChatWidget::setInputText(const QString& text) {
	d->input->setText(text);
}

void ChatWidget::clearInput() {
	d->input->clear();
}

void ChatWidget::setEditMode(bool active) {
	if (active && !d->features.editDelete) {
		return;
	}
	d->editMode = active;
	d->editBar->setVisible(active);
	d->input->setPlaceholderText(active
		? tr("Редактирование сообщения…") : tr("Сообщение…"));
}

bool ChatWidget::isEditMode() const {
	return d->editMode;
}

void ChatWidget::refresh() {
	if (d->model) {
		d->model->reload();
	}
}

void ChatWidget::submit(const QString& text) {
	const QString body = text.trimmed();
	if (body.isEmpty()) {
		return;
	}

	// Отправку выполняет потребитель: у виджета нет ни транспорта, ни
	// хранилища. Успешная отправка очищает поле — вызывающий знает об этом
	// раньше, чем сообщение вернётся обратно по сети.
	emit messageSubmitted(body);
}
