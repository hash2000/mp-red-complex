#include "Content/CollabModule/documents/collab_chat_document.h"
#include "Libs/ChatWidgets/chat_theme.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/sticker_pack_service.h"
#include "Content/CollabModule/storage/collab_chat_storage.h"
#include "Content/CollabModule/widgets/collab_authority_banner.h"
#include "Content/CollabModule/widgets/collab_chat_widget.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Resources/resources.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

struct CollabChatDocument::Private {
	CollabChatDocument* q = nullptr;
	CollabHostService* host = nullptr;
	LanguageService* languages = nullptr;
	QString chatId;
	QString serviceId;
	PeerId hostPeer;
	QString lastSharedTitle;
	CollabChatWidget* widget = nullptr;

	/// Внешний редактор длинного сообщения: один на документ.
	QPointer<DocumentWidget> editor;
	std::shared_ptr<ContextBuffer> editorBuffer;
	QPointer<StickerPackService> stickerService;
	QPointer<DocumentWidget> stickerManager;

	bool isPersonal() const {
		return serviceId.isEmpty();
	}

	/// Прочитать тему чата из профиля и отдать её виджету.
	void loadTheme();
	void syncSharedTitle();
	void openEditor(const QString& text);
	void applyEditorState(const std::shared_ptr<CommandContext>& editorContext,
		const std::shared_ptr<ContextBuffer>& buffer);
	void openStickerPackManager();
};

namespace {

/// Документ чата показывает длинное сообщение в `text-editor` документа:
/// такие же настройки, но с номерами строк.
QVariantMap messageEditorVariables(const QString& text) {
	QVariantMap variables;
	variables.insert(QStringLiteral("data"), text);
	variables.insert(QStringLiteral("language"), QStringLiteral("markdown"));
	variables.insert(QStringLiteral("editor.word-wrap"), true);
	variables.insert(QStringLiteral("editor.line-numbers"), true);
	variables.insert(QStringLiteral("editor.folding"), false);
	return variables;
}

} // namespace

CollabChatDocument::CollabChatDocument(CollabHostService* host,
	const QString& chatId, const QString& serviceId,
	LanguageService* languages, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->host = host;
	d->languages = languages;
	d->chatId = chatId;
	d->serviceId = serviceId;
	d->widget = new CollabChatWidget(host, serviceId, chatId, languages, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	if (!serviceId.isEmpty()) {
		auto* banner = new CollabAuthorityBanner(host, serviceId, this);
		layout->addWidget(banner, 0);
	}
	layout->addWidget(d->widget);
	connect(d->widget, &CollabChatWidget::statusMessage, this,
		[this](const QString& message, bool error) {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (!controller) {
				return;
			}
			if (error) {
				controller->printError(message);
			}
			else {
				controller->printSuccess(message);
			}
		});
	connect(d->widget, &CollabChatWidget::editRequested, this,
		[this](const QString& text) {
			d->openEditor(text);
		});
	connect(d->widget, &CollabChatWidget::manageStickerPacksRequested, this,
		[this] { d->openStickerPackManager(); });
	if (host && !serviceId.isEmpty()) {
		connect(host, &CollabHostService::servicesChanged, this,
			[this] { d->syncSharedTitle(); });
		connect(host, &CollabHostService::remoteCatalogChanged, this,
			[this](const PeerId&) { d->syncSharedTitle(); });
		connect(host, &CollabHostService::joinedServicesChanged, this,
			[this] { d->syncSharedTitle(); });
	}
}

CollabChatDocument::~CollabChatDocument() = default;

void CollabChatDocument::setStickerService(StickerPackService* service) {
	d->stickerService = service;
	d->widget->setStickerService(service);
}

void CollabChatDocument::Private::openStickerPackManager() {
	if (!stickerService || !q->context()) {
		return;
	}
	auto* ui = DocumentsUiController::from(q->context());
	auto* registry = ui ? ui->widgets() : nullptr;
	auto* window = ui ? ui->mainWindow() : nullptr;
	if (!registry || !window) {
		return;
	}
	if (stickerManager) {
		const QString id = stickerManager->property("document.id").toString();
		if (!id.isEmpty()) {
			window->showWidget(id);
			return;
		}
	}

	const QString type = QStringLiteral("collab-sticker-pack");
	const auto info = registry->typeInfo(type);
	if (!info) {
		qWarning() << "CollabChatDocument: collab-sticker-pack is not registered";
		return;
	}
	const QString documentId = registry->documentId(type,
		QUuid::createUuid().toString(QUuid::WithoutBraces));

	WidgetBuildHandler handler;
	handler.className = info->className;
	handler.xtype = info->xtype;
	handler.name = documentId;
	handler.title = QObject::tr("Стикер-пак");
	handler.singletone = info->singletone;
	handler.parent = window;
	handler.context = q->context();

	QVariantMap variables;
	const QString packId = stickerService->packs().isEmpty()
		? QString() : stickerService->packs().first().id;
	variables.insert(QStringLiteral("sticker.pack"), packId);
	auto* document = window->createWidget(documentId,
		MainWindow::WidgetKind::Document, handler.title, QString(),
		[registry, type, handler]() { return registry->build(type, handler); },
		QString(), type, q->context(), variables);
	auto* result = qobject_cast<DocumentWidget*>(document);
	if (result) {
		result->setProperty("document.id", documentId);
		result->setRestorable(false);
		stickerManager = result;
	}
}

void CollabChatDocument::Private::loadTheme() {
	ChatTheme theme;
	if (auto* controller = q->context()
		? q->context()->commandController() : nullptr) {
		if (auto* resources = controller->resources()) {
			const auto themeDir = resources->Directories.get(
				QStringLiteral("path.theme"));
			if (themeDir) {
				theme = ChatTheme::loadFromThemeDirectory(themeDir->absolutePath());
				// Профиль мог быть создан до появления chat.yaml: берём
				// одноимённую тему из эталонной конфигурации, не подменяя
				// пользовательскую настройку.
				if (!QFileInfo::exists(
					themeDir->filePath(QStringLiteral("chat.yaml")))) {
					if (const auto configs = resources->Directories.get(
						QStringLiteral("path.configurations"))) {
						const QString fallback = configs->filePath(
							QStringLiteral("assets/themes/%1").arg(
								QFileInfo(themeDir->absolutePath()).fileName()));
						if (QFileInfo::exists(
							QDir(fallback).filePath(QStringLiteral("chat.yaml")))) {
							theme = ChatTheme::loadFromThemeDirectory(fallback);
						}
					}
				}
			}
		}
	}
	if (widget) {
		widget->setTheme(theme);
	}
}

void CollabChatDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
	d->syncSharedTitle();
}

void CollabChatDocument::onContextAttached() {
	if (auto documentContext = context()) {
		d->hostPeer = normalizePeerId(
			documentContext->variable(QStringLiteral("collab.host")).toByteArray());
		d->widget->setCollabHostPeer(d->hostPeer);
		const auto service = (d->serviceId.isEmpty() || !d->host)
			? std::nullopt
			: d->host->sharedServiceDescriptor(d->serviceId, d->hostPeer);
		documentContext->setVariable(QStringLiteral("location"),
			service ? service->name : QStringLiteral("Чат"));
		documentContext->setVariable(QStringLiteral("chat.id"), d->chatId);
		if (!d->serviceId.isEmpty()) {
			documentContext->setVariable(QStringLiteral("collab.service"),
				d->serviceId);
		}
	}
	d->syncSharedTitle();
	// Тему читает документ: только у него есть доступ к профилю.
	d->loadTheme();
	// MainWindow выставляет title команды («Чат») после setContext/onContextAttached.
	QTimer::singleShot(0, this, [this] { d->syncSharedTitle(); });
}

void CollabChatDocument::Private::syncSharedTitle() {
	if (!widget || serviceId.isEmpty()) {
		if (widget) {
			widget->refreshTitle();
		}
		return;
	}
	if (!host) {
		return;
	}
	const auto descriptor = host->sharedServiceDescriptor(serviceId, hostPeer);
	if (descriptor && !descriptor->name.trimmed().isEmpty()) {
		const QString name = descriptor->name.trimmed();
		lastSharedTitle = name;
		if (q->title() != name) {
			q->setTitle(name);
		}
		if (auto documentContext = q->context(); documentContext
			&& documentContext->variable(QStringLiteral("location")).toString() != name) {
			documentContext->setVariable(QStringLiteral("location"), name);
		}
	}
	widget->refreshTitle();
}

void CollabChatDocument::Private::openEditor(const QString& text) {
	const auto documentContext = q->context();
	auto* ui = DocumentsUiController::from(documentContext);
	auto* registry = ui ? ui->widgets() : nullptr;
	auto* window = ui ? ui->mainWindow() : nullptr;
	if (!registry || !window) {
		return;
	}

	// Внешний редактор один: повторное нажатие показывает уже открытый,
	// иначе текст дописывался бы в два разных документа.
	if (editor) {
		const auto editorId = editor->property("document.id").toString();
		if (!editorId.isEmpty()) {
			window->showWidget(editorId);
		}
		return;
	}

	const QString type = QStringLiteral("text-editor");
	const auto info = registry->typeInfo(type);
	if (!info) {
		qWarning() << "CollabChatDocument: text-editor is not registered";
		return;
	}

	const auto documentId = registry->documentId(type,
		QUuid::createUuid().toString(QUuid::WithoutBraces));

	WidgetBuildHandler handler;
	handler.className = info->className;
	handler.xtype = info->xtype;
	handler.name = documentId;
	handler.title = QObject::tr("Сообщение");
	handler.singletone = info->singletone;
	handler.parent = window;
	handler.context = documentContext;

	// Текст живёт в общем буфере `data` контекста чата — так его находит
	// `PagedTextDocument` и другие редакторы с тегом `buffer-editor`.
	// После сохранения забираем результат в строку ввода.
	if (!documentContext) {
		return;
	}
	auto buffer = std::make_shared<ContextBuffer>(text);
	buffer->setMimeTypes({ QStringLiteral("text/markdown") });
	if (!documentContext->setBuffer(QStringLiteral("data"), buffer)) {
		return;
	}
	editorBuffer = buffer;

	auto* document = window->createWidget(documentId,
		MainWindow::WidgetKind::Document, handler.title, QString(),
		[registry, type, handler]() { return registry->build(type, handler); },
		QString(), type, documentContext, messageEditorVariables(text));
	auto* result = qobject_cast<DocumentWidget*>(document);
	if (!result) {
		documentContext->removeBuffer(QStringLiteral("data"));
		editorBuffer.reset();
		return;
	}
	result->setProperty("document.id", documentId);
	editor = result;

	// Документ может умереть раньше чата: держим слабые ссылки, чтобы не
	// обращаться к освобождённому контексту.
	const auto editorContext = window->documentContext(documentId);
	if (!editorContext) {
		return;
	}
	std::weak_ptr<CommandContext> weakContext = editorContext;
	std::weak_ptr<ContextBuffer> weakBuffer = buffer;
	QObject::connect(editorContext.get(), &CommandContext::eventFired, q,
		[this, weakContext, weakBuffer](const QString& event) {
			if (event != CommandContext::documentSaveCompleteEvent()) {
				return;
			}
			applyEditorState(weakContext.lock(), weakBuffer.lock());
		});
}

void CollabChatDocument::Private::applyEditorState(
	const std::shared_ptr<CommandContext>& editorContext,
	const std::shared_ptr<ContextBuffer>& buffer) {
	Q_UNUSED(editorContext);
	if (!widget) {
		return;
	}

	// Сохранение вернуло текст обратно в строку ввода: чат открывается
	// с того места, где пользователь закончил писать в редакторе.
	const QString text = buffer ? buffer->text() : QString();
	widget->setInputText(text);
	if (!q->context()) {
		return;
	}
	q->context()->removeBuffer(QStringLiteral("data"));
	editorBuffer.reset();
}
