#include "Content/CollabModule/widgets/collab_chat_widget.h"
#include "Content/CollabModule/chat/chat_entry_builder.h"
#include "Content/CollabModule/chat/chat_input.h"
#include "Content/CollabModule/chat/chat_theme.h"
#include "Content/CollabModule/chat/chat_widget.h"
#include "Content/CollabModule/chat/collab_chat_message.h"
#include "Libs/Feed/feed/feed_block_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/sticker_pack_service.h"
#include "Content/CollabModule/storage/collab_chat_storage.h"
#include "Content/CollabModule/storage/collab_media_store.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Feed/model/feed_model.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QChildEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMimeDatabase>
#include <QMimeType>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace {

QString safeAlt(const QString& text) {
	QString alt = text;
	alt.replace(QLatin1Char('['), QLatin1Char('('));
	alt.replace(QLatin1Char(']'), QLatin1Char(')'));
	alt.remove(QLatin1Char('\n'));
	return alt;
}

QString cleanStickerToken(const QString& token) {
	QString clean = token.trimmed();
	if (clean.startsWith(QLatin1Char(':')) && clean.endsWith(QLatin1Char(':'))
		&& clean.size() >= 2) {
		clean = clean.mid(1, clean.size() - 2);
	}
	return clean;
}

QStringList localFilePaths(const QMimeData* mime) {
	QStringList paths;
	if (!mime || !mime->hasUrls()) {
		return paths;
	}
	for (const auto& url : mime->urls()) {
		if (!url.isLocalFile()) {
			continue;
		}
		const QFileInfo info(url.toLocalFile());
		if (info.isFile()) {
			paths.append(info.absoluteFilePath());
		}
	}
	return paths;
}

void installDropFilterTree(QWidget* widget, QObject* owner, bool isRoot) {
	if (!widget || (!isRoot && widget->isWindow())) {
		return;
	}
	widget->installEventFilter(owner);
	const auto children = widget->findChildren<QWidget*>(QString(),
		Qt::FindDirectChildrenOnly);
	for (auto* child : children) {
		installDropFilterTree(child, owner, false);
	}
}

} // namespace

class CollabChatWidget::Private {
public:
	CollabChatWidget* q = nullptr;
	CollabHostService* host = nullptr;
	LanguageService* languages = nullptr;
	QString serviceId;
	QString chatId;
	PeerId hostPeer;
	QLabel* channelTitle = nullptr;
	QPushButton* shareButton = nullptr;
	ChatWidget* chat = nullptr;
	Feed::Model* model = nullptr;
	ChatTheme theme;
	QPointer<StickerPackService> stickerPacks;
	QHash<QString, QString> remoteStickerHashes;
	QHash<QString, QString> pendingOpenFiles;
	bool mediaSignalConnected = false;
	bool modelAttachmentsScanned = false;
	QString editingId;
	QString draftBeforeEdit;
	bool reloadScheduled = false;
	QMetaObject::Connection incomingMessageConnection;
	QMetaObject::Connection removedMessageConnection;

	bool isPersonal() const {
		return serviceId.isEmpty();
	}

	/// Идентификатор комнаты: у личного чата — chatId, у сервиса — сервис.
	QString roomId() const {
		return isPersonal() ? chatId : serviceId;
	}

	CollabMediaStore* media() const {
		return host ? host->mediaStore() : nullptr;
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
	void scheduleReload();
	CollabChatStorage* storage() const;
	bool ownMessageData(const QVariant& data, CollabChatMessage* out = nullptr) const;
	CollabChatMessage toViewMessage(const ChatMessage& message) const;
	void sendSticker(const QString& token);
	void applyMediaWiring();
	void refreshFeedContext();
	void registerMessageAttachments(const QJsonArray& attachments);
	void registerModelAttachments();
	Feed::StickerMedia stickerMediaFor(const QString& token);
	QPixmap stickerPixmapFor(const QString& token);
	void openMediaSource(const QString& source, const QString& fileName = {});
	void openStickerMediaData(const Feed::StickerMedia& mediaData);

	QVector<ChatStickerPackChoice> buildStickerChoices() const {
		QVector<ChatStickerPackChoice> result;
		if (!stickerPacks) {
			return result;
		}
		for (const auto& pack : stickerPacks->packs()) {
			ChatStickerPackChoice choice;
			choice.id = pack.id;
			choice.name = pack.name;
			choice.title = pack.title;
			for (const auto& sticker : stickerPacks->packStickers(pack.id, true)) {
				ChatStickerChoice item;
				item.name = sticker.name;
				item.emoji = sticker.emoji;
				// В токене используется UUID пака, а не отображаемое имя:
				// у разных пользователей могут быть одноимённые паки.
				item.token = StickerPackService::markdownToken(pack.id,
					sticker.name);
				QPixmap preview;
				if (!sticker.mime.startsWith(QStringLiteral("video/"))) {
					preview.loadFromData(sticker.data);
				}
				item.preview = preview;
				choice.stickers.append(item);
			}
			result.append(choice);
		}
		return result;
	}
};

void CollabChatWidget::Private::applyTheme() {
	if (!chat) {
		return;
	}

	// Документ отдаёт тему виджету целиком: библиотека ленты не знает ни о
	// профиле, ни о путях конфигурации.
	chat->setTheme(theme);
	applyMediaWiring();
}

void CollabChatWidget::Private::applyMediaWiring() {
	if (!chat || !chat->inputWidget()) {
		return;
	}
	auto* input = chat->inputWidget();
	const QString room = roomId();
	QPointer<CollabHostService> hostGuard = host;

	input->setMediaHandlers(
		[hostGuard](const QString& filePath, QString* error) -> QString {
			if (!hostGuard) {
				if (error) {
					*error = QStringLiteral("Служба чата недоступна.");
				}
				return {};
			}
			auto* store = hostGuard->mediaStore();
			if (!store) {
				if (error) {
					*error = QStringLiteral("Хранилище вложений недоступно.");
				}
				return {};
			}
			const QString mime = CollabMediaStore::mimeForFile(filePath);
			const QString source = store->importFileSource(filePath, nullptr, error);
			if (source.isEmpty()) {
				return {};
			}
			const QFileInfo info(filePath);
			if (CollabMediaStore::isImageMime(mime) || CollabMediaStore::isImageFile(filePath)) {
				return QStringLiteral("![%1](%2)").arg(
					safeAlt(info.completeBaseName()), source);
			}
			if (CollabMediaStore::isVideoMime(mime) || CollabMediaStore::isVideoFile(filePath)) {
				return QStringLiteral("!video[%1](%2)").arg(
					safeAlt(info.completeBaseName()), source);
			}
			return QStringLiteral("!file[%1](%2)").arg(
				safeAlt(info.fileName()), source);
		},
		[hostGuard](const QImage& image, QString* error) -> QString {
			if (!hostGuard || image.isNull()) {
				return {};
			}
			QByteArray bytes;
			QBuffer buffer(&bytes);
			buffer.open(QIODevice::WriteOnly);
			if (!image.save(&buffer, "PNG")) {
				if (error) {
					*error = QStringLiteral("Не удалось упаковать картинку в PNG.");
				}
				return {};
			}
			auto* store = hostGuard->mediaStore();
			const QString hash = store->put(bytes, QStringLiteral("image/png"),
				0, error);
			return hash.isEmpty() ? QString()
				: QStringLiteral("![%1](%2)").arg(QStringLiteral("image"),
					CollabMediaStore::sourceForHash(hash));
		});
	input->setStickerPacksLoader(
		[this]() -> QVector<ChatStickerPackChoice> {
			return buildStickerChoices();
		});

	Feed::BlockContext context = chat->blockContext();
	context.languages = languages;
	context.media = [hostGuard, room](const QString& source) -> QByteArray {
		if (!hostGuard) {
			return {};
		}
		auto* store = hostGuard->mediaStore();
		const auto hash = CollabMediaStore::hashFromSource(source);
		if (!hash || !store) {
			return {};
		}
		const QByteArray data = store->get(*hash);
		if (data.isEmpty() && store->autoDownload()) {
			hostGuard->requestMedia(*hash, room, nullptr);
		}
		return data;
	};
	context.stickers = [this](const QString& token) -> QPixmap {
		return stickerPixmapFor(token);
	};
	context.stickerMedia = [this](const QString& token) -> Feed::StickerMedia {
		return stickerMediaFor(token);
	};
	context.openStickerMedia = [this](const Feed::StickerMedia& mediaData) {
		openStickerMediaData(mediaData);
	};
	context.stickerMaxWidth = theme.stickerMaxWidth;
	context.stickerMaxHeight = theme.stickerMaxHeight;
	context.stickerPlaceholderHeight = theme.stickerPlaceholderHeight;
	context.openMedia = [this](const QString& source) {
		openMediaSource(source);
	};
	context.openFile = [this](const QString& source, const QString& fileName) {
		openMediaSource(source, fileName);
	};
	context.extendContextMenu = [this](QMenu* menu, const QVariant& data) {
		if (!menu) {
			return;
		}
		CollabChatMessage message;
		if (!ownMessageData(data, &message)) {
			return;
		}
		auto* editAction = menu->addAction(CollabChatWidget::tr("Редактировать"));
		editAction->setObjectName(QStringLiteral("CollabChatEditMessage"));
		editAction->setProperty("collabChatAction", QStringLiteral("edit"));
		editAction->setProperty("messageId", message.id);
		auto* deleteAction = menu->addAction(CollabChatWidget::tr("Удалить"));
		deleteAction->setObjectName(QStringLiteral("CollabChatDeleteMessage"));
		deleteAction->setProperty("collabChatAction", QStringLiteral("delete"));
		deleteAction->setProperty("messageId", message.id);
	};
	context.handleContextMenuAction = [this](QAction* action,
		const QVariant&) -> bool {
		if (!action) {
			return false;
		}
		const QString kind = action->property("collabChatAction").toString();
		const QString messageId = action->property("messageId").toString();
		if (kind == QLatin1String("edit")) {
			q->startEditMessage(messageId);
			return true;
		}
		if (kind == QLatin1String("delete")) {
			QString error;
			if (!q->deleteMessage(messageId, &error)) {
				emit q->statusMessage(error.isEmpty()
					? CollabChatWidget::tr("Не удалось удалить сообщение.") : error,
					true);
			}
			return true;
		}
		return false;
	};
	chat->setBlockContext(context);

	if (auto* store = media(); store && !mediaSignalConnected) {
		mediaSignalConnected = true;
		QObject::connect(store, &CollabMediaStore::mediaAvailable, q,
			[this](const QString& hash) {
				refreshFeedContext();
				if (pendingOpenFiles.contains(hash)) {
					const QString pendingName = pendingOpenFiles.take(hash);
					QTimer::singleShot(0, q, [this, hash, pendingName] {
						openMediaSource(CollabMediaStore::sourceForHash(hash),
							pendingName);
					});
				}
			});
	}
}

void CollabChatWidget::Private::refreshFeedContext() {
	if (!chat) {
		return;
	}
	Feed::BlockContext context = chat->blockContext();
	context.languages = languages;
	chat->setBlockContext(context);
}

void CollabChatWidget::Private::registerMessageAttachments(
	const QJsonArray& attachments) {
	for (const auto& value : attachments) {
		const QJsonObject item = value.toObject();
		const QString hash = item.value(QStringLiteral("hash")).toString().toLower();
		const QString name = item.value(QStringLiteral("name")).toString();
		if (!name.isEmpty() && CollabMediaStore::isHexHash(hash)) {
			remoteStickerHashes.insert(name, hash);
		}
	}
}

void CollabChatWidget::Private::registerModelAttachments() {
	if (modelAttachmentsScanned || !model) {
		return;
	}
	modelAttachmentsScanned = true;
	for (const auto& entry : model->entries()) {
		if (entry.data.canConvert<CollabChatMessage>()) {
			registerMessageAttachments(
				entry.data.value<CollabChatMessage>().attachments);
		}
	}
}

Feed::StickerMedia CollabChatWidget::Private::stickerMediaFor(
	const QString& token) {
	Feed::StickerMedia result;
	const QString clean = cleanStickerToken(token);
	if (stickerPacks) {
		if (const auto info = stickerPacks->stickerMedia(token)) {
			QString packTitle;
			if (const auto pack = stickerPacks->findPack(info->packId)) {
				packTitle = pack->title.isEmpty() ? pack->name : pack->title;
			}
			result.data = info->data;
			result.mime = info->mime.isEmpty()
				? QStringLiteral("image/png") : info->mime;
			result.packName = packTitle;
			result.name = info->name;
			return result;
		}
	}

	if (!remoteStickerHashes.contains(clean)) {
		registerModelAttachments();
	}
	const QString hash = remoteStickerHashes.value(clean);
	auto* store = media();
	if (hash.isEmpty() || !store) {
		return result;
	}
	result.data = store->get(hash);
	if (const auto mi = store->info(hash)) {
		result.mime = mi->mime;
	}
	if (result.mime.isEmpty()) {
		result.mime = QStringLiteral("image/png");
	}
	if (result.data.isEmpty() && host) {
		const_cast<CollabHostService*>(host)->requestMedia(hash, roomId(), nullptr);
	}
	if (clean.contains(QLatin1Char('/'))) {
		result.packName = clean.section(QLatin1Char('/'), 0, 0);
	}
	result.name = clean.section(QLatin1Char('/'), -1);
	return result;
}

QPixmap CollabChatWidget::Private::stickerPixmapFor(const QString& token) {
	if (stickerPacks) {
		const QPixmap local = stickerPacks->stickerPixmap(token);
		if (!local.isNull()) {
			return local;
		}
	}
	const QString clean = cleanStickerToken(token);
	if (!remoteStickerHashes.contains(clean)) {
		registerModelAttachments();
	}
	const QString hash = remoteStickerHashes.value(clean);
	auto* store = media();
	if (hash.isEmpty() || !store) {
		return {};
	}
	QPixmap pixmap;
	pixmap.loadFromData(store->get(hash));
	if (pixmap.isNull() && host) {
		const_cast<CollabHostService*>(host)->requestMedia(hash, roomId(), nullptr);
	}
	return pixmap;
}

void CollabChatWidget::Private::openStickerMediaData(
	const Feed::StickerMedia& mediaData) {
	if (mediaData.data.isEmpty()) {
		return;
	}
	QString suffix = QMimeDatabase().mimeTypeForName(mediaData.mime)
		.preferredSuffix().toLower();
	static const QRegularExpression safeExt(
		QStringLiteral("^[a-z0-9]{1,8}$"));
	if (!safeExt.match(suffix).hasMatch()) {
		suffix = QStringLiteral("bin");
	}
	const QString dirPath = QStandardPaths::writableLocation(
		QStandardPaths::TempLocation) + QStringLiteral("/redcomplex-stickers");
	QDir().mkpath(dirPath);
	const QString filePath = dirPath + QLatin1Char('/')
		+ QUuid::createUuid().toString(QUuid::WithoutBraces)
		+ QLatin1Char('.') + suffix;
	QFile file(filePath);
	if (file.open(QIODevice::WriteOnly)) {
		file.write(mediaData.data);
		file.close();
		QDesktopServices::openUrl(QUrl::fromLocalFile(filePath));
	}
}

void CollabChatWidget::Private::openMediaSource(const QString& source,
	const QString& fileName) {
	auto* store = media();
	if (const auto hash = CollabMediaStore::hashFromSource(source)) {
		if (store && store->has(*hash)) {
			const QString path = store->materializeFile(*hash, fileName);
			if (!path.isEmpty()) {
				QDesktopServices::openUrl(QUrl::fromLocalFile(path));
				return;
			}
			emit q->statusMessage(
				QStringLiteral("Не удалось подготовить файл для открытия."), true);
			return;
		}
		if (host && store) {
			pendingOpenFiles.insert(*hash, fileName);
			QString error;
			if (host->requestMedia(*hash, roomId(), &error)) {
				emit q->statusMessage(QStringLiteral(
					"Файл запрошен у участников и откроется после загрузки."), false);
			}
			else {
				pendingOpenFiles.remove(*hash);
				emit q->statusMessage(error.isEmpty()
					? QStringLiteral("Не удалось запросить файл у участников.")
					: error, true);
			}
			return;
		}
		emit q->statusMessage(
			QStringLiteral("Медиа пока недоступно."), true);
		return;
	}
	if (source.contains(QStringLiteral("://"))) {
		QDesktopServices::openUrl(QUrl(source));
	}
	else {
		QDesktopServices::openUrl(QUrl::fromLocalFile(source));
	}
}

void CollabChatWidget::Private::updateTitle() {
	if (!channelTitle) {
		return;
	}

	if (isPersonal()) {
		if (channelTitle->text() != CollabChatWidget::tr("Чат")) {
			channelTitle->setText(CollabChatWidget::tr("Чат"));
		}
		return;
	}

	const auto service = host
		? host->sharedServiceDescriptor(serviceId, hostPeer) : std::nullopt;
	const QString text = service && !service->name.isEmpty()
		? service->name : CollabChatWidget::tr("Чат");
	if (channelTitle->text() != text) {
		channelTitle->setText(text);
	}
}

CollabChatStorage* CollabChatWidget::Private::storage() const {
	return model ? dynamic_cast<CollabChatStorage*>(model->storage()) : nullptr;
}

bool CollabChatWidget::Private::ownMessageData(const QVariant& data,
	CollabChatMessage* out) const {
	if (!data.canConvert<CollabChatMessage>()) {
		return false;
	}
	const CollabChatMessage message = data.value<CollabChatMessage>();
	const QString self = host ? host->localSubject() : QString();
	if (self.isEmpty() || message.author != self) {
		return false;
	}
	if (out) {
		*out = message;
	}
	return true;
}

CollabChatMessage CollabChatWidget::Private::toViewMessage(
	const ChatMessage& message) const {
	CollabChatMessage incoming;
	incoming.id = message.id;
	incoming.author = message.author;
	incoming.authorName = message.authorName;
	incoming.text = message.text;
	incoming.timestampMs = message.timestampMs;
	incoming.color = message.color;
	incoming.own = !message.author.isEmpty()
		&& message.author == (host ? host->localSubject() : QString());
	incoming.attachments = message.attachments;
	return incoming;
}

void CollabChatWidget::Private::scheduleReload() {
	if (reloadScheduled || !model) {
		return;
	}
	reloadScheduled = true;
	QTimer::singleShot(0, q, [this] {
		reloadScheduled = false;
		if (model) {
			model->reload();
		}
	});
}

void CollabChatWidget::Private::attachIncoming() {
	if (!host || !model) {
		return;
	}

	QObject::disconnect(incomingMessageConnection);
	QObject::disconnect(removedMessageConnection);
	incomingMessageConnection = QObject::connect(host,
		&CollabHostService::chatMessageReceived, q,
		[this](const QString& service, const ChatMessage& message) {
			if (service != roomId() || !model || message.deleted) {
				return;
			}

			registerMessageAttachments(message.attachments);
			const CollabChatMessage incoming = toViewMessage(message);
			Feed::Entry entry;
			entry.id = incoming.id;
			entry.sequence = incoming.timestampMs;
			entry.data = QVariant::fromValue(incoming);
			if (model->contains(incoming.id)) {
				model->update(entry);
				return;
			}
			if (!model->entries().isEmpty()
				&& message.timestampMs < model->entries().first().sequence) {
				scheduleReload();
				return;
			}
			model->append(entry);
		});
	removedMessageConnection = QObject::connect(host,
		&CollabHostService::chatMessageRemoved, q,
		[this](const QString& service, const QString& messageId) {
			if (service != roomId() || !model) {
				return;
			}
			model->remove(messageId);
			if (editingId == messageId) {
				q->cancelEditMessage();
			}
		});
}

void CollabChatWidget::Private::sendSticker(const QString& token) {
	const QString body = token.trimmed();
	if (!chat || body.isEmpty() || chat->inputWidget()->isReadOnly()) {
		return;
	}
	auto* storage = model
		? dynamic_cast<CollabChatStorage*>(model->storage()) : nullptr;
	if (!storage) {
		emit q->statusMessage(CollabChatWidget::tr("История чата недоступна."), true);
		return;
	}
	// Стикер уходит сразу отдельным сообщением; набранный черновик в строке
	// ввода остаётся нетронутым (в отличие от sendMessage).
	QString error;
	if (!storage->append(body, &error)) {
		emit q->statusMessage(error.isEmpty()
			? QStringLiteral("Не удалось отправить стикер.") : error, true);
	}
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

	if (!editingId.isEmpty()) {
		QString error;
		if (!storage->edit(editingId, text, &error)) {
			emit q->statusMessage(error.isEmpty()
				? QStringLiteral("Не удалось сохранить правку сообщения.") : error,
				true);
			return;
		}
		q->cancelEditMessage();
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
	connect(d->chat->inputWidget(), &ChatInput::mediaError, this,
		[this](const QString& message) {
			emit statusMessage(message, true);
		});
	connect(d->chat->inputWidget(), &ChatInput::manageStickerPacksRequested, this,
		&CollabChatWidget::manageStickerPacksRequested);
	d->applyTheme();
	d->attachIncoming();

	connect(d->chat, &ChatWidget::editRequested, this,
		&CollabChatWidget::editRequested);
	connect(d->chat, &ChatWidget::cancelEditRequested, this,
		&CollabChatWidget::cancelEditMessage);
	connect(d->chat, &ChatWidget::statusMessage, this,
		&CollabChatWidget::statusMessage);
	connect(d->chat, &ChatWidget::messageSubmitted, this,
		[this](const QString& text) { d->sendMessage(text); });
	connect(d->chat, &ChatWidget::stickerSubmitted, this,
		[this](const QString& token) { d->sendSticker(token); });
	connect(d->model, &Feed::Model::statusMessage, this,
		&CollabChatWidget::statusMessage);
	connect(d->model, &Feed::Model::appended, this, [this](const Feed::Entry&) {
		d->updateTitle();
	});
	if (d->host) {
		connect(d->host, &CollabHostService::servicesChanged, this,
			[this] { d->updateTitle(); });
		connect(d->host, &CollabHostService::remoteCatalogChanged, this,
			[this](const PeerId&) { d->updateTitle(); });
		connect(d->host, &CollabHostService::joinedServicesChanged, this,
			[this] { d->updateTitle(); });
	}

	d->chat->setOwnAuthor(host ? host->localSubject() : QString());
	refresh();

	// Сам чат становится ближайшим acceptDrops-предком вместо DocumentArea,
	// а фильтр на всех потомках перехватывает сброс и на дочерних acceptDrops.
	setAcceptDrops(true);
	installDropFilterTree(this, this, true);
}

CollabChatWidget::~CollabChatWidget() = default;

bool CollabChatWidget::handleFileDrag(QEvent* event) {
	const QEvent::Type type = event->type();
	if (type != QEvent::DragEnter && type != QEvent::DragMove
		&& type != QEvent::Drop) {
		return false;
	}
	auto* dragEvent = static_cast<QDragMoveEvent*>(event);
	auto* input = d->chat && d->chat->inputWidget()
		? d->chat->inputWidget() : nullptr;
	if (!input || input->isReadOnly()) {
		return false;
	}
	const QStringList paths = localFilePaths(dragEvent->mimeData());
	if (paths.isEmpty()) {
		return false;
	}
	if (auto* modal = QApplication::activeModalWidget()) {
		if (modal->isVisible() && modal != window()) {
			return false;
		}
	}

	dragEvent->acceptProposedAction();
	if (type == QEvent::Drop) {
		// Событие поглощается целиком: глобальный DocumentArea не откроет файл.
		input->addFileAttachments(paths);
	}
	return true;
}

void CollabChatWidget::dragEnterEvent(QDragEnterEvent* event) {
	if (!handleFileDrag(event)) {
		QWidget::dragEnterEvent(event);
	}
}

void CollabChatWidget::dragMoveEvent(QDragMoveEvent* event) {
	if (!handleFileDrag(event)) {
		QWidget::dragMoveEvent(event);
	}
}

void CollabChatWidget::dropEvent(QDropEvent* event) {
	if (!handleFileDrag(event)) {
		QWidget::dropEvent(event);
	}
}

bool CollabChatWidget::eventFilter(QObject* watched, QEvent* event) {
	if (event->type() == QEvent::ChildAdded) {
		auto* child = static_cast<QChildEvent*>(event)->child();
		if (auto* childWidget = qobject_cast<QWidget*>(child)) {
			installDropFilterTree(childWidget, this, false);
		}
	}
	else if (handleFileDrag(event)) {
		return true;
	}
	return QWidget::eventFilter(watched, event);
}

void CollabChatWidget::setStickerService(StickerPackService* service) {
	d->stickerPacks = service;
	d->applyMediaWiring();
}

StickerPackService* CollabChatWidget::stickerService() const {
	return d->stickerPacks.data();
}

void CollabChatWidget::refresh() {
	d->updateTitle();
	d->modelAttachmentsScanned = false;
	if (d->model) {
		d->model->reload();
	}
}

void CollabChatWidget::refreshTitle() {
	d->updateTitle();
}

void CollabChatWidget::setCollabHostPeer(const PeerId& hostPeer) {
	const PeerId normalized = normalizePeerId(hostPeer);
	if (d->hostPeer == normalized) {
		return;
	}
	d->hostPeer = normalized;
	d->updateTitle();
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

bool CollabChatWidget::startEditMessage(const QString& messageId) {
	if (!d->chat || !d->model || messageId.isEmpty()) {
		return false;
	}
	for (const auto& entry : d->model->entries()) {
		if (entry.id != messageId
			|| !entry.data.canConvert<CollabChatMessage>()) {
			continue;
		}
		CollabChatMessage message;
		if (!d->ownMessageData(entry.data, &message)) {
			emit statusMessage(tr("Нельзя редактировать чужое сообщение."), true);
			return false;
		}
		if (d->editingId.isEmpty()) {
			d->draftBeforeEdit = d->chat->inputText();
		}
		d->chat->clearInput();
		d->editingId = messageId;
		d->chat->setEditMode(true);
		d->chat->setInputText(message.text);
		return true;
	}
	return false;
}

void CollabChatWidget::cancelEditMessage() {
	if (!d->chat || d->editingId.isEmpty()) {
		return;
	}
	const QString draft = d->draftBeforeEdit;
	d->editingId.clear();
	d->draftBeforeEdit.clear();
	d->chat->setEditMode(false);
	d->chat->clearInput();
	if (!draft.isEmpty()) {
		d->chat->setInputText(draft);
	}
}

QString CollabChatWidget::editingMessageId() const {
	return d->editingId;
}

bool CollabChatWidget::editMessage(const QString& messageId,
	const QString& text, QString* error) {
	auto* chatStorage = d->storage();
	if (!chatStorage) {
		if (error) {
			*error = tr("История чата недоступна.");
		}
		return false;
	}
	return chatStorage->edit(messageId, text, error);
}

bool CollabChatWidget::deleteMessage(const QString& messageId, QString* error) {
	auto* chatStorage = d->storage();
	if (!chatStorage) {
		if (error) {
			*error = tr("История чата недоступна.");
		}
		return false;
	}
	const bool removed = chatStorage->remove(messageId, error);
	if (removed && d->editingId == messageId) {
		d->editingId.clear();
		d->draftBeforeEdit.clear();
		if (d->chat) {
			d->chat->setEditMode(false);
			d->chat->clearInput();
		}
	}
	return removed;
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
