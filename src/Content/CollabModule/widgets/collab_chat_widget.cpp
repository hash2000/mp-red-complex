#include "Content/CollabModule/widgets/collab_chat_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/storage/collab_chat_storage.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/CollabChat/chat/chat_history_model.h"
#include "Libs/CollabChat/chat/chat_theme.h"
#include "Libs/CollabChat/chat/chat_widget.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Resources/resources.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

class CollabChatWidget::Private {
public:
	CollabHostService* host = nullptr;
	LanguageService* languages = nullptr;
	QString serviceId;
	QString chatId;
	QLabel* channelTitle = nullptr;
	QPushButton* shareButton = nullptr;
	ChatWidget* chat = nullptr;
	ChatHistoryModel* model = nullptr;
	ChatTheme theme;

	bool isPersonal() const {
		return serviceId.isEmpty();
	}

	/// Идентификатор комнаты: у личного чата — chatId, у сервиса — сервис.
	QString roomId() const {
		return isPersonal() ? chatId : serviceId;
	}

	void loadTheme(CommandController* controller);
	void applyTheme();
	void updateTitle();
	void attachIncoming();
};

void CollabChatWidget::Private::loadTheme(CommandController* controller) {
	theme = ChatTheme();
	if (!controller) {
		return;
	}

	auto* resources = controller->resources();
	if (!resources) {
		return;
	}

	// Тема профиля: у каждого профиля свой `chat.yaml`. Если файла ещё нет
	// (профиль создан раньше), берём одноимённую тему эталонной конфигурации.
	const auto themeDir = resources->Directories.get(QStringLiteral("path.theme"));
	if (!themeDir) {
		return;
	}

	const QString themePath = themeDir->absolutePath();
	theme = ChatTheme::loadFromThemeDirectory(themePath);
	if (QFileInfo::exists(QDir(themePath).filePath(QStringLiteral("chat.yaml")))) {
		return;
	}

	if (const auto configs = resources->Directories.get(
		QStringLiteral("path.configurations"))) {
		const QString fallback = configs->filePath(
			QStringLiteral("assets/themes/%1")
				.arg(QFileInfo(themePath).fileName()));
		if (QFileInfo::exists(QDir(fallback).filePath(QStringLiteral("chat.yaml")))) {
			theme = ChatTheme::loadFromThemeDirectory(fallback);
		}
	}
}

void CollabChatWidget::Private::applyTheme() {
	if (!chat) {
		return;
	}

	chat->setTheme(theme);
	FormattedBlockContext context = chat->blockContext();
	context.languages = languages;
	context.theme.background = theme.background;
	context.theme.accent = theme.accent;
	context.theme.blockSpacing = theme.bubbleSpacing;
	chat->setBlockContext(context);
}

void CollabChatWidget::Private::updateTitle() {
	if (!channelTitle) {
		return;
	}

	if (isPersonal()) {
		channelTitle->setText(CollabChatWidget::tr("Чат"));
		return;
	}

	const auto service = host ? host->service(serviceId) : std::nullopt;
	channelTitle->setText(service ? service->name : CollabChatWidget::tr("Чат"));
}

void CollabChatWidget::Private::attachIncoming() {
	if (!host || !model) {
		return;
	}

	// Своё сообщение журнал сообщает как входящее, поэтому подписка
	// проверяет, что оно относится к этой комнате: чужие чаты сюда не идут.
	QObject::connect(host, &CollabHostService::chatMessageReceived,
		model->parent(), [this](const QString& service, const ChatMessage& message) {
			if (service != roomId() || !model) {
				return;
			}
			if (model->containsMessage(message.id)) {
				return;
			}

			CollabChatMessage incoming;
			incoming.id = message.id;
			incoming.author = message.author;
			incoming.authorName = message.authorName;
			incoming.text = message.text;
			incoming.timestampMs = message.timestampMs;
			incoming.own = !message.author.isEmpty()
				&& message.author == (host ? host->localSubject() : QString());
			model->appendMessage(incoming);
		});
}

CollabChatWidget::CollabChatWidget(CollabHostService* host,
	const QString& serviceId, const QString& chatId,
	LanguageService* languages, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->languages = languages;
	d->serviceId = serviceId;
	d->chatId = chatId.isEmpty() ? serviceId : chatId;
	setObjectName(QStringLiteral("CollabChatRoot"));

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	auto* header = new QWidget(this);
	header->setObjectName(QStringLiteral("CollabChatHeader"));
	auto* headerLayout = new QHBoxLayout(header);
	headerLayout->setContentsMargins(12, 6, 12, 6);
	headerLayout->setSpacing(8);
	d->channelTitle = new QLabel(this);
	d->channelTitle->setObjectName(QStringLiteral("CollabChatChannel"));
	headerLayout->addWidget(d->channelTitle, 1);
	if (d->isPersonal()) {
		d->shareButton = new QPushButton(QStringLiteral("Поделиться"), header);
		d->shareButton->setObjectName(QStringLiteral("CollabChatShare"));
		d->shareButton->setToolTip(QStringLiteral("Сделать чат сервисом"));
		headerLayout->addWidget(d->shareButton);
		connect(d->shareButton, &QPushButton::clicked, this,
			&CollabChatWidget::shareChat);
	}
	layout->addWidget(header);

	d->chat = new ChatWidget(this);
	layout->addWidget(d->chat, 1);

	// История живёт в модели, модель — в хранилище поверх журнала
	// коллаборации: сеть и UI остаются разными слоями.
	d->model = new ChatHistoryModel(this);
	d->model->setStorage(std::make_unique<CollabChatStorage>(host,
		d->isPersonal() ? QString() : d->serviceId,
		d->isPersonal() ? d->chatId : QString()));
	d->chat->setModel(d->model);
	if (languages) {
		d->chat->setLanguageService(languages);
	}
	d->loadTheme(nullptr);
	d->applyTheme();
	d->attachIncoming();

	connect(d->chat, &ChatWidget::editRequested, this,
		&CollabChatWidget::editRequested);
	connect(d->chat, &ChatWidget::statusMessage, this,
		&CollabChatWidget::statusMessage);
	connect(d->chat, &ChatWidget::messageSubmitted, this, [this](const QString&) {
		d->updateTitle();
	});
	connect(d->model, &ChatHistoryModel::statusMessage, this,
		&CollabChatWidget::statusMessage);
	connect(d->model, &ChatHistoryModel::messageAppended, this,
		[this](const CollabChatEntry&) { d->updateTitle(); });

	d->chat->setOwnAuthor(host ? host->localSubject() : QString());
	refresh();
}

CollabChatWidget::~CollabChatWidget() = default;

void CollabChatWidget::refresh() {
	d->updateTitle();
	if (d->model) {
		d->model->reload();
	}
}

void CollabChatWidget::reloadTheme() {
	// Тему передаёт документ: у виджета нет своего контекста, а документ
	// знает, откуда взять `path.theme` профиля.
	d->loadTheme(nullptr);
	d->applyTheme();
	if (d->model) {
		d->model->reload();
	}
}

void CollabChatWidget::setInputText(const QString& text) {
	if (d->chat) {
		d->chat->setInputText(text);
	}
}

void CollabChatWidget::appendMessageText(const QString& text) {
	if (!d->chat || text.isEmpty()) {
		return;
	}

	const QString current = d->chat->inputText();
	if (current.isEmpty()) {
		d->chat->setInputText(text);
		return;
	}
	d->chat->setInputText(current + QLatin1Char('\n') + text);
}

void CollabChatWidget::shareChat() {
	if (!d->host) {
		return;
	}

	QString serviceId;
	QString error;
	const QString path = d->host->chatDatabasePath(d->chatId);
	if (!d->host->shareDocument(QStringLiteral("collab-chat"), d->chatId,
		QStringLiteral("Чат"), QStringLiteral("Чат"), QStringLiteral("file"),
		path, &serviceId, &error)) {
		emit statusMessage(
			QStringLiteral("Чат не опубликован: %1").arg(error), true);
		return;
	}

	d->serviceId = serviceId;
	if (d->shareButton) {
		d->shareButton->setVisible(false);
		d->model->setStorage(std::make_unique<CollabChatStorage>(d->host,
			d->serviceId, QString()));
		d->attachIncoming();
	}
	refresh();
	emit statusMessage(QStringLiteral("Чат опубликован как сервис."), false);
}
