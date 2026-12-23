#include "Libs/CollabChat/chat/chat_widget.h"

#include "Libs/BaseWidgets/formatted_list/formatted_block_widget.h"
#include "Libs/CollabChat/chat/chat_history_model.h"
#include "Libs/CollabChat/chat/chat_history_view.h"
#include "Libs/CollabChat/chat/chat_input.h"

#include <QLabel>
#include <QVBoxLayout>

class ChatWidget::Private {
public:
	ChatWidget* q = nullptr;
	ChatHistoryModel* model = nullptr;
	ChatHistoryView* history = nullptr;
	ChatInput* input = nullptr;
	QString ownAuthor;
	FormattedBlockContext context;
	ChatTheme theme;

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

	d->history = new ChatHistoryView(this);
	// История занимает всё свободное место, строка ввода прижата к низу и
	// растёт вместе с текстом.
	layout->addWidget(d->history, 1);

	d->input = new ChatInput(this);
	layout->addWidget(d->input, 0);

	connect(d->input, &ChatInput::submitRequested, this, &ChatWidget::submit);
	connect(d->input, &ChatInput::editRequested, this, &ChatWidget::openEditor);
	connect(d->history, &ChatHistoryView::olderRequested, this,
		&ChatWidget::olderRequested);
	connect(d->input, &ChatInput::heightChanged, this, [this](int) {
		updateGeometry();
	});

	d->applyTheme();
}

ChatWidget::~ChatWidget() = default;

void ChatWidget::setModel(ChatHistoryModel* model) {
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

	// Подгрузку вглубь запускает вид списка, а модель отвечает за неё:
	// виджет только озвучивает результат.
	disconnect(d->history, &ChatHistoryView::olderRequested, this, nullptr);
	connect(d->history, &ChatHistoryView::olderRequested, this, [this] {
		if (d->model && d->model->hasOlder() && d->model->loadOlder()) {
			return;
		}
		emit olderRequested();
	});
	connect(model, &ChatHistoryModel::statusMessage, this,
		&ChatWidget::statusMessage);
}

ChatHistoryModel* ChatWidget::model() const {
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
	d->input->setLanguageService(service);
	d->context.languages = service;
	d->history->setBlockContext(d->context);
}

void ChatWidget::setBlockContext(const FormattedBlockContext& context) {
	d->context = context;
	d->history->setBlockContext(context);
}

const FormattedBlockContext& ChatWidget::blockContext() const {
	return d->context;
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

	if (!d->model) {
		emit statusMessage(QStringLiteral("История чата недоступна."), true);
		return;
	}

	QString error;
	if (!d->model->sendMessage(body, &error)) {
		emit statusMessage(error.isEmpty()
			? QStringLiteral("Не удалось отправить сообщение.") : error, true);
		return;
	}

	d->input->clear();
	emit messageSubmitted(body);
}

void ChatWidget::openEditor(const QString& text) {
	emit editRequested(text);
}
