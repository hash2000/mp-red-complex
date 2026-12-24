#include "Content/CollabModule/widgets/collab_chat_widget.h"
#include "Content/CollabModule/chat/chat_entry_builder.h"
#include "Content/CollabModule/chat/chat_theme.h"
#include "Content/CollabModule/chat/chat_widget.h"
#include "Content/CollabModule/chat/collab_chat_message.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/storage/collab_chat_storage.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Feed/model/feed_model.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

class CollabChatWidget::Private {
public:
	CollabChatWidget* q = nullptr;
	CollabHostService* host = nullptr;
	LanguageService* languages = nullptr;
	QString serviceId;
	QString chatId;
	QLabel* channelTitle = nullptr;
	QPushButton* shareButton = nullptr;
	ChatWidget* chat = nullptr;
	Feed::Model* model = nullptr;
	ChatTheme theme;

	bool isPersonal() const {
		return serviceId.isEmpty();
	}

	/// Идентификатор комнаты: у личного чата — chatId, у сервиса — сервис.
	QString roomId() const {
		return isPersonal() ? chatId : serviceId;
	}

	/// Хранилище истории: журнал коллаборации под контрактом ленты.
	std::unique_ptr<CollabChatStorage> makeStorage() const {
		return std::make_unique<CollabChatStorage>(host,
			isPersonal() ? QString() : serviceId,
			isPersonal() ? chatId : QString());
	}

	void applyTheme();
	void updateTitle();
	void attachIncoming();
	void sendMessage(const QString& text);
};

void CollabChatWidget::Private::applyTheme() {
	if (!chat) {
		return;
	}

	// Документ отдаёт тему виджету целиком: библиотека ленты не знает ни о
	// профиле, ни о путях конфигурации.
	chat->setTheme(theme);
	Feed::BlockContext context = chat->blockContext();
	context.languages = languages;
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
	QObject::connect(host, &CollabHostService::chatMessageReceived, q,
		[this](const QString& service, const ChatMessage& message) {
			if (service != roomId() || !model) {
				return;
			}
			if (model->contains(message.id)) {
				return;
			}

			CollabChatMessage incoming;
			incoming.id = message.id;
			incoming.author = message.author;
			incoming.authorName = message.authorName;
			incoming.text = message.text;
			incoming.timestampMs = message.timestampMs;
			incoming.color = message.color;
			incoming.own = !message.author.isEmpty()
				&& message.author == (host ? host->localSubject() : QString());

			// Запись несёт сообщение в данных: карточки соберёт вид чата по
			// текущей теме, а модель останется равнодушной к оформлению.
			Feed::Entry entry;
			entry.id = incoming.id;
			entry.sequence = incoming.timestampMs;
			entry.data = QVariant::fromValue(incoming);
			model->append(entry);
		});
}

void CollabChatWidget::Private::sendMessage(const QString& text) {
	if (!chat || text.isEmpty()) {
		return;
	}

	auto* storage = model
		? dynamic_cast<CollabChatStorage*>(model->storage()) : nullptr;
	if (!storage) {
		emit q->statusMessage(QStringLiteral("История чата недоступна."), true);
		return;
	}

	// Отправку выполняет хранилище модуля: у ленты нет ни сети, ни очереди
	// сообщений. Сообщение вернётся входящим событием журнала, поэтому эха
	// здесь не делаем — иначе сообщение показалось бы дважды.
	QString error;
	if (!storage->append(text, &error)) {
		emit q->statusMessage(error.isEmpty()
			? QStringLiteral("Не удалось отправить сообщение.") : error, true);
		return;
	}

	// Поле очищается только после успешной отправки: при ошибке текст
	// остаётся у пользователя.
	chat->clearInput();
}

CollabChatWidget::CollabChatWidget(CollabHostService* host,
	const QString& serviceId, const QString& chatId,
	LanguageService* languages, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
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

	// История живёт в модели ленты, модель — в хранилище поверх журнала
	// коллаборации: сеть и UI остаются разными слоями.
	d->model = new Feed::Model(this);
	d->model->setStorage(d->makeStorage());
	d->chat->setModel(d->model);
	if (languages) {
		d->chat->setLanguageService(languages);
	}
	d->applyTheme();
	d->attachIncoming();

	connect(d->chat, &ChatWidget::editRequested, this,
		&CollabChatWidget::editRequested);
	connect(d->chat, &ChatWidget::statusMessage, this,
		&CollabChatWidget::statusMessage);
	connect(d->chat, &ChatWidget::messageSubmitted, this,
		[this](const QString& text) { d->sendMessage(text); });
	connect(d->model, &Feed::Model::statusMessage, this,
		&CollabChatWidget::statusMessage);
	connect(d->model, &Feed::Model::appended, this, [this](const Feed::Entry&) {
		d->updateTitle();
	});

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

const ChatTheme& CollabChatWidget::theme() const {
	return d->theme;
}

void CollabChatWidget::setTheme(const ChatTheme& theme) {
	// Тему читает документ: у виджета нет своего контекста, а документ знает,
	// откуда взять `path.theme` профиля.
	d->theme = theme;
	d->applyTheme();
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
	}
	d->model->setStorage(d->makeStorage());
	d->attachIncoming();
	refresh();
	emit statusMessage(QStringLiteral("Чат опубликован как сервис."), false);
}
