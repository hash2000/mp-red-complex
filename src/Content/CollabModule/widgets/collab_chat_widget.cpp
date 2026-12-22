#include "Content/CollabModule/widgets/collab_chat_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/Collab/chat/chat_message.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QVBoxLayout>

class CollabChatWidget::Private {
public:
	CollabHostService* host = nullptr;
	QString serviceId;
	QString chatId;
	QLabel* channelTitle = nullptr;
	QListWidget* messages = nullptr;
	QLineEdit* input = nullptr;
};

CollabChatWidget::CollabChatWidget(CollabHostService* host,
	const QString& serviceId, const QString& chatId, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;
	d->chatId = chatId.isEmpty() ? serviceId : chatId;
	setObjectName(QStringLiteral("CollabChatRoot"));

	auto* layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	auto* right = new QWidget(this);
	auto* rightLayout = new QVBoxLayout(right);
	rightLayout->setContentsMargins(0, 0, 0, 0);
	rightLayout->setSpacing(0);
	d->channelTitle = new QLabel(QStringLiteral("Чат"), right);
	d->channelTitle->setObjectName(QStringLiteral("CollabChatChannel"));
	rightLayout->addWidget(d->channelTitle);
	d->messages = new QListWidget(right);
	d->messages->setObjectName(QStringLiteral("CollabChatMessages"));
	d->messages->setWordWrap(true);
	d->messages->setSelectionMode(QAbstractItemView::NoSelection);
	rightLayout->addWidget(d->messages, 1);
	auto* inputRow = new QHBoxLayout();
	inputRow->setContentsMargins(12, 8, 12, 12);
	d->input = new QLineEdit(right);
	d->input->setObjectName(QStringLiteral("CollabChatInput"));
	d->input->setPlaceholderText(QStringLiteral("Написать сообщение…"));
	auto* sendButton = new QPushButton(QStringLiteral("Отправить"), right);
	sendButton->setObjectName(QStringLiteral("CollabChatSend"));
	inputRow->addWidget(d->input, 1);
	inputRow->addWidget(sendButton);
	rightLayout->addLayout(inputRow);
	layout->addWidget(right, 1);

	if (d->serviceId.isEmpty()) {
		auto* share = new QPushButton(QStringLiteral("Поделиться"), right);
		share->setToolTip(QStringLiteral("Сделать чат сервисом"));
		inputRow->addWidget(share);
		connect(share, &QPushButton::clicked, this, &CollabChatWidget::shareChat);
	}

	connect(sendButton, &QPushButton::clicked, this,
		&CollabChatWidget::sendMessage);
	connect(d->input, &QLineEdit::returnPressed, this,
		&CollabChatWidget::sendMessage);
	if (host) {
		connect(host, &CollabHostService::chatMessageReceived, this,
			[this](const QString& service, const ChatMessage&) {
				if (service == d->serviceId) {
					refresh();
				}
			});
	}
	refresh();
}

CollabChatWidget::~CollabChatWidget() = default;

void CollabChatWidget::refresh() {
	if (!d->host) {
		return;
	}
	const auto service = d->serviceId.isEmpty()
		? std::nullopt : d->host->service(d->serviceId);
	const QString title = service ? service->name : QStringLiteral("Чат");
	d->channelTitle->setText(title);
	d->messages->clear();
	const auto history = d->serviceId.isEmpty()
		? d->host->localChatHistory(d->chatId, 500)
		: d->host->chatHistory(d->serviceId, 500);
	for (const auto& message : history) {
		const QString author = message.authorName.isEmpty()
			? message.author : message.authorName;
		auto* item = new QListWidgetItem(QStringLiteral("%1  ·  %2\n%3")
			.arg(author,
				QDateTime::fromMSecsSinceEpoch(message.timestampMs)
					.toString(QStringLiteral("HH:mm")),
				message.text), d->messages);
		item->setSizeHint(QSize(0, 44));
	}
	d->messages->scrollToBottom();
}

void CollabChatWidget::sendMessage() {
	if (!d->host) {
		return;
	}
	const QString text = d->input->text().trimmed();
	if (text.isEmpty()) {
		return;
	}
	QString error;
	const bool sent = d->serviceId.isEmpty()
		? d->host->appendLocalChat(d->chatId, text, &error)
		: d->host->sendChat(d->serviceId, text, &error);
	if (!sent) {
		emit statusMessage(QStringLiteral("Чат: %1").arg(error), true);
		return;
	}
	d->input->clear();
	refresh();
}

void CollabChatWidget::shareChat() {
	QString serviceId;
	QString error;
	const QString path = d->host->chatDatabasePath(d->chatId);
	if (!d->host->shareDocument(QStringLiteral("collab-chat"), d->chatId,
		QStringLiteral("Чат"), QStringLiteral("Чат"), QStringLiteral("file"),
		path, &serviceId, &error)) {
		emit statusMessage(QStringLiteral("Чат не опубликован: %1").arg(error), true);
		return;
	}
	d->serviceId = serviceId;
	emit statusMessage(QStringLiteral("Чат опубликован как сервис."), false);
	refresh();
}
