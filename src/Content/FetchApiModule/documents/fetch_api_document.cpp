#include "Content/FetchApiModule/documents/fetch_api_document.h"
#include "Content/FetchApiModule/models/fetch_opt.h"
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/FetchApiModule/services/fetch_service.h"
#include "Content/FetchApiModule/widgets/fetch_api_widget.h"

#include "Libs/Base/background_task_registry.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/properties/elided_path_field.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/ui/main_window/new_document_dialog.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMetaType>
#include <QPointer>
#include <QShortcut>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <utility>

namespace {

/// Идентификаторы свойств панели «Свойства» в группе «Параметры отправки».
const QString kHandlerProperty = QStringLiteral("handler");
const QString kSslPolicyProperty = QStringLiteral("ssl-policy");
const QString kSslCaFileProperty = QStringLiteral("ssl-ca-file");
const QString kTimeoutProperty = QStringLiteral("timeout-ms");
const QString kConnectionTimeoutProperty = QStringLiteral("connection-timeout-ms");
const QString kVerboseProperty = QStringLiteral("verbose");

/// Пределы тайм-аутов в свойствах: 0 — бесконечно, -1 — умолчание приложения.
constexpr double kTimeoutMaxValue = 3600000;
constexpr double kTimeoutStep = 1000;

/// Идентификатор группы свойств, которую раскрывает значок у кнопки
/// «Отправить».
const QString kRequestGroup = QStringLiteral("request");

/// Группы параметров встроенных text-editor'ов запроса и ответа. По умолчанию
/// свёрнуты (как и остальные группы панели «Свойства»), чтобы длинный список
/// параметров не занимал место.
const QString kRequestEditorGroup = QStringLiteral("request-editor");
const QString kResponseEditorGroup = QStringLiteral("response-editor");

/// Свойства редактора запроса. Набор совпадает с редактором ответа; ширина
/// табуляции — общий системный параметр, отдельной настройки у FetchApi нет.
const QString kRequestWordWrapProperty = QStringLiteral("request-wordwrap");
const QString kRequestFontSizeProperty = QStringLiteral("request-font-size");
const QString kRequestLineNumbersProperty = QStringLiteral("request-line-numbers");
const QString kRequestLanguageProperty = QStringLiteral("request-language");
const QString kRequestFoldingProperty = QStringLiteral("request-folding");

/// Переменные контекста с параметрами редактора запроса. Имена с точкой
/// отделяют настройки встроенного редактора от параметров HTTP-запроса.
const QString kRequestEditorFontSize = QStringLiteral("request-editor.font-size");
const QString kRequestEditorWordWrap = QStringLiteral("request-editor.word-wrap");
const QString kRequestEditorLineNumbers =
	QStringLiteral("request-editor.line-numbers");
const QString kRequestEditorFolding = QStringLiteral("request-editor.folding");
const QString kRequestEditorLanguage = QStringLiteral("request-editor.language");

/// Свойства редактора ответа.
const QString kResponseWordWrapProperty = QStringLiteral("response-wordwrap");
const QString kResponseFontSizeProperty = QStringLiteral("response-font-size");
const QString kResponseLineNumbersProperty = QStringLiteral("response-line-numbers");
const QString kResponseLanguageProperty = QStringLiteral("response-language");
const QString kResponseFoldingProperty = QStringLiteral("response-folding");

/// Переменные контекста с параметрами редактора ответа.
const QString kResponseEditorFontSize =
	QStringLiteral("response-editor.font-size");
const QString kResponseEditorWordWrap =
	QStringLiteral("response-editor.word-wrap");
const QString kResponseEditorLineNumbers =
	QStringLiteral("response-editor.line-numbers");
const QString kResponseEditorFolding =
	QStringLiteral("response-editor.folding");
const QString kResponseEditorLanguage =
	QStringLiteral("response-editor.language");

/// Пределы параметров редактора.
constexpr double kEditorFontSizeMin = 6;
constexpr double kEditorFontSizeMax = 72;

/// Прочитать метод запроса из контекста; некорректное значение игнорируется.
std::optional<FetchApiMethod> methodFromContext(const QVariant& value) {
	return From<FetchApiMethod>::from(value.toString());
}

std::optional<FetchApiSslPolicy> sslPolicyFromContext(const QVariant& value) {
	return From<FetchApiSslPolicy>::from(value.toString());
}

std::optional<FetchApiHandlerType> handlerFromContext(const QVariant& value) {
	return From<FetchApiHandlerType>::from(value.toString());
}

/// Подпись типа обработчика в панели свойств (сейчас реализован только REST).
QString handlerTitle(FetchApiHandlerType handler) {
	return handler == FetchApiHandlerType::Rest ? QStringLiteral("REST") : QString();
}

QString sslPolicyTitle(FetchApiSslPolicy policy) {
	switch (policy) {
	case FetchApiSslPolicy::Strict:
		return QStringLiteral("Strict");
	case FetchApiSslPolicy::TrustCustomCa:
		return QStringLiteral("Trust custom CA");
	case FetchApiSslPolicy::IgnoreErrors:
		return QStringLiteral("Ignore errors");
	}

	return QStringLiteral("Strict");
}

std::optional<FetchApiSslPolicy> sslPolicyFromTitle(const QString& title) {
	if (title == QStringLiteral("Strict")) {
		return FetchApiSslPolicy::Strict;
	}
	if (title == QStringLiteral("Trust custom CA")) {
		return FetchApiSslPolicy::TrustCustomCa;
	}
	if (title == QStringLiteral("Ignore errors")) {
		return FetchApiSslPolicy::IgnoreErrors;
	}

	return From<FetchApiSslPolicy>::from(title);
}

} // namespace

struct FetchApiDocument::Private {
	FetchApiDocument* q = nullptr;

	FetchApiWidget* widget = nullptr;
	DocumentRibbon* ribbon = nullptr;
	RibbonButton* sendButton = nullptr;
	RibbonButton* cancelButton = nullptr;
	QPointer<BackgroundTaskRegistry> tasks;
	QMetaObject::Connection taskCancelConnection;
	QString taskId;
	/// Поле в панели свойств; панель пересоздаёт редактор, поэтому указатель
	/// должен обнуляться вместе с ним.
	QPointer<ElidedPathField> requestField;
	/// true — документ сам обновляет виджет или контекст: обратная реакция
	/// на изменение переменных в это время не нужна.
	bool applying = false;

	/// Параметры встроенных редакторов (запрос и ответ). Загружаются из
	/// `documents.text.*` при привязке контекста и меняются в свойствах.
	FetchApiEditorSettings requestEditorSettings;
	FetchApiEditorSettings responseEditorSettings;

	QWidget* createRequestPropertiesEditor(QWidget* parent);
	QWidget* createRequestEditorPropertiesEditor(QWidget* parent);
	QWidget* createResponseEditorPropertiesEditor(QWidget* parent);
	QList<PropertyData> requestProperties() const;
	QList<PropertyData> requestEditorProperties() const;
	QList<PropertyData> responseEditorProperties() const;
	/// Пары «идентификатор языка, подпись» из сервиса подсветки.
	QList<QPair<QString, QString>> languageItems() const;
	QString languageTitle(const QString& id) const;
	QString languageId(const QString& title) const;
	void applyRequestProperty(const QString& id, const QVariant& value);
	void applyRequestEditorProperty(const QString& id, const QVariant& value);
	void applyResponseEditorProperty(const QString& id, const QVariant& value);
	/// Читает значения `documents.text.*` из контекста и применяет их к
	/// редакторам запроса и ответа.
	void loadEditorSettings();
	void syncTaskSubscription();
	void startBackgroundTask();
	void endBackgroundTask();
	/// Записать параметры встроенных редакторов в переменные контекста:
	/// порождаемый документ получает их при создании.
	void writeEditorSettingsToContext();
	/// Значение переменной контекста; пустая строка и отсутствие переменной
	/// считаются незаданными.
	std::optional<QVariant> contextSetting(const QString& name) const;
	/// Фактические параметры редактора запроса, включая язык «Авто».
	FetchApiEditorSettings effectiveRequestSettings() const;
	/// Фактические параметры редактора ответа, включая язык «Авто».
	FetchApiEditorSettings effectiveResponseSettings() const;
	void writeContextVariable(const char* name, const QVariant& value);
	/// Подключает сервисы, которые виджет берёт из контекста: подсветку
	/// (язык ответа) и справочник известных заголовков.
	void applyServices();

	/// Диалог выбора документа-редактора с фильтром по тегам. Возвращает
	/// выбранный xtype либо пустую строку.
	QString selectEditorType();
	/// Создать документ выбранного типа. linked = true — в контексте
	/// fetch-api с общим буфером `data` (правки возвращаются в body);
	/// false — независимая копия в глобальном контексте.
	DocumentWidget* createBodyDocument(const QString& type, const QString& text,
		const QString& title, bool linked,
		const FetchApiEditorSettings& settings);
	/// Забрать текст из общего буфера и настройки редактора после сохранения
	/// внешнего документа.
	void applyExternalEditorState(const std::shared_ptr<CommandContext>& editorContext,
		const std::shared_ptr<ContextBuffer>& buffer);
	void editRequestBody();
	void copyBodyToDocument(bool response);

	QPointer<DocumentWidget> externalEditor;
};

FetchApiDocument::FetchApiDocument(FetchApiService* service, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setGlyph(QStringLiteral("🌐"));
	setTitle(tr("Fetch API"));

	d->widget = new FetchApiWidget(service, this);

	// Лента документа содержит функцию «Отправить»; её параметры
	// (тип запроса и обработка TLS) редактируются в панели «Свойства».
	d->ribbon = new DocumentRibbon(this);
	auto* requestGroup = d->ribbon->addGroup(tr("Запрос"));
	d->sendButton = d->ribbon->addButton(requestGroup, QStringLiteral("📨"),
		tr("Отправить запрос (Ctrl+Enter)"), kRequestGroup);
	connect(d->sendButton, &RibbonButton::clicked, this, [this] {
		if (d->widget) {
			d->widget->sendRequest();
		}
	});
	d->cancelButton = d->ribbon->addButton(requestGroup, QStringLiteral("✖"),
		tr("Отменить запрос"));
	d->cancelButton->setObjectName(QStringLiteral("FetchCancelRequestButton"));
	d->cancelButton->setEnabled(false);
	connect(d->cancelButton, &RibbonButton::clicked, this, [this] {
		if (!d->widget) {
			return;
		}

		if (d->tasks && !d->taskId.isEmpty()) {
			// Помечает задачу отменяемой и шлёт taskCancelRequested (подписка
			// выше прерывает сетевой запрос); прямой вызов ниже идемпотентен.
			d->tasks->requestCancel(d->taskId);
		}
		d->widget->cancelRequest();
	});
	connect(d->ribbon, &DocumentRibbon::propertiesRequested, this,
		[this](const QString& groupId) {
			showProperties(groupId);
		});

	// Лента документа по умолчанию развёрнута: действия («Отправить»)
	// должны быть видны сразу. Переключатель в правом углу и Ctrl+Enter
	// остаются доступны при сворачивании.
	auto* sendShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")),
		this);
	// Клавиша работает, только когда фокус внутри документа: иначе она
	// перехватывала бы Ctrl+Enter в консоли или другом документе.
	sendShortcut->setContext(Qt::WidgetWithChildrenShortcut);
	connect(sendShortcut, &QShortcut::activated, this, [this] {
		if (d->widget) {
			d->widget->sendRequest();
		}
	});

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(d->ribbon, 0);
	layout->addWidget(d->widget, 1);

	// Параметры запроса попадают в контекст перед отправкой, поэтому даже
	// после перезапуска документ можно восстановить из переменных.
	connect(d->widget, &FetchApiWidget::requestStarted,
		this, &FetchApiDocument::writeRequestToContext);
	// Правка полей запроса сразу переносится в контекст: состояние документа
	// всегда актуально (UI → контекст).
	connect(d->widget, &FetchApiWidget::requestEdited,
		this, &FetchApiDocument::writeRequestToContext);
	connect(d->widget, &FetchApiWidget::requestEdited, this, [this] {
		if (d->requestField) {
			d->requestField->setText(QStringLiteral("%1 %2")
				.arg(Format<FetchApiMethod>::format(d->widget->method()),
					d->widget->location()));
		}
	});
	connect(d->widget, &FetchApiWidget::requestStarted, this, [this] {
		if (d->sendButton) {
			d->sendButton->setEnabled(false);
		}
		if (d->cancelButton) {
			d->cancelButton->setEnabled(true);
		}
		d->startBackgroundTask();
	});
	connect(d->widget, &FetchApiWidget::downloadProgress, this,
		[this](qint64 received, qint64 total) {
			if (!d->tasks || d->taskId.isEmpty()) {
				return;
			}

			if (total > 0) {
				d->tasks->setTaskProgress(d->taskId,
					qBound(0, static_cast<int>(qreal(received) * 100 / qreal(total)), 100));
			}
			else {
				d->tasks->setTaskProgress(d->taskId, -1);
			}
		});
	connect(d->widget, &FetchApiWidget::requestStarted, this, [this] {
		if (!d->widget->verbose()) {
			return;
		}

		auto context = this->context();
		auto* controller = context ? context->commandController() : nullptr;
		if (controller) {
			controller->print(QStringLiteral("fetch-api: запрос\n%1")
				.arg(d->widget->requestOptions().describeRequest()));
		}
	});
	connect(d->widget, &FetchApiWidget::requestFinished,
		this, &FetchApiDocument::onRequestFinished);
	connect(d->widget, &FetchApiWidget::requestFinished, this, [this](const FetchApiResult&) {
		if (d->sendButton) {
			d->sendButton->setEnabled(true);
		}
		if (d->cancelButton) {
			d->cancelButton->setEnabled(false);
		}
		d->endBackgroundTask();
	});
	connect(d->widget, &FetchApiWidget::requestFailed, this,
		[this](const QString& message) {
			if (d->sendButton) {
				d->sendButton->setEnabled(true);
			}
			if (d->cancelButton) {
				d->cancelButton->setEnabled(false);
			}
			d->endBackgroundTask();
			printError(message);
		});

	// Кнопки справа от тела запроса/ответа: внешний редактор и копирование.
	connect(d->widget, &FetchApiWidget::editRequestBodyRequested, this,
		[this] { d->editRequestBody(); });
	connect(d->widget, &FetchApiWidget::copyBodyToDocumentRequested, this,
		[this](bool response) { d->copyBodyToDocument(response); });
}

FetchApiDocument::~FetchApiDocument() {
	if (d->widget) {
		d->widget->cancelRequest();
	}
	d->endBackgroundTask();
}

void FetchApiDocument::Private::syncTaskSubscription() {
	QObject::disconnect(taskCancelConnection);
	taskCancelConnection = { };

	auto context = q->context();
	auto* controller = context ? context->commandController() : nullptr;
	tasks = controller ? controller->backgroundTasks() : nullptr;
	if (!tasks) {
		return;
	}

	taskCancelConnection = QObject::connect(tasks,
		&BackgroundTaskRegistry::taskCancelRequested, q,
		[this](const QString& id) {
			if (!id.isEmpty() && id == taskId && widget) {
				widget->cancelRequest();
			}
		});
}

void FetchApiDocument::Private::startBackgroundTask() {
	endBackgroundTask();
	syncTaskSubscription();

	if (!tasks || !widget) {
		return;
	}

	taskId = QStringLiteral("fetch-api.%1")
		.arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
	tasks->beginTask(taskId, q->tr("FetchApi: %1 %2")
		.arg(Format<FetchApiMethod>::format(widget->method()), widget->location()),
		false, true);
	tasks->setTaskProgress(taskId, -1);
}

void FetchApiDocument::Private::endBackgroundTask() {
	if (!taskId.isEmpty()) {
		if (tasks) {
			tasks->endTask(taskId);
		}
		taskId.clear();
	}
}

FetchApiWidget* FetchApiDocument::widget() const {
	return d->widget;
}

void FetchApiDocument::Private::writeContextVariable(const char* name, const QVariant& value) {
	q->setDocumentVariable(QString::fromLatin1(name), value);
}

void FetchApiDocument::Private::applyServices() {
	auto context = q->context();
	auto* controller = context ? context->commandController() : nullptr;
	auto* services = controller ? controller->services() : nullptr;
	if (!services || !widget) {
		return;
	}

	// Подсветка ответа и справочник заголовков живут в реестре сервисов.
	widget->setLanguageService(services->get<LanguageService>());
	widget->setHeadersService(services->get<FetchApiHeadersService>());
}

QString FetchApiDocument::Private::selectEditorType() {
	const auto context = q->context();
	auto* ui = DocumentsUiController::from(context);
	auto* registry = ui ? ui->widgets() : nullptr;
	auto* window = ui ? ui->mainWindow() : nullptr;
	if (!registry || !window) {
		return {};
	}

	NewDocumentDialog dialog(registry, context, q);
	// Тег `buffer-editor` отмечает документы, умеющие править текстовый
	// буфер. Сейчас это text-editor; список берётся из базы documents.
	dialog.setTagFilter({ QStringLiteral("buffer-editor") });
	if (dialog.exec() != QDialog::Accepted) {
		return {};
	}

	return dialog.documentType();
}

DocumentWidget* FetchApiDocument::Private::createBodyDocument(const QString& type,
	const QString& text, const QString& title, bool linked,
	const FetchApiEditorSettings& settings) {
	if (type.isEmpty()) {
		return nullptr;
	}

	const auto context = q->context();
	auto* ui = DocumentsUiController::from(context);
	auto* registry = ui ? ui->widgets() : nullptr;
	auto* window = ui ? ui->mainWindow() : nullptr;
	if (!registry || !window) {
		return nullptr;
	}

	const auto info = registry->typeInfo(type);
	if (!info) {
		return nullptr;
	}

	const auto documentId = registry->documentId(type,
		QUuid::createUuid().toString(QUuid::WithoutBraces));

	// Редактор в контексте fetch-api видит общий буфер `data` и возвращает
	// правки в body; независимая копия создаётся в глобальном контексте.
	const std::shared_ptr<CommandContext> creator = linked
		? context
		: (context ? context->globalContext() : nullptr);

	WidgetBuildHandler handler;
	handler.className = info->className;
	handler.xtype = info->xtype;
	handler.name = documentId;
	handler.title = title;
	handler.singletone = info->singletone;
	handler.parent = window;
	handler.context = creator;

	// Параметры форматирования нужны внешнему редактору как стартовые:
	// после сохранения они вернутся в FetchApi.
	QVariantMap variables;
	variables.insert(QStringLiteral("data"), text);
	if (!settings.language.isEmpty()) {
		variables.insert(QStringLiteral("language"), settings.language);
	}
	variables.insert(QStringLiteral("editor.font-size"), settings.fontSize);
	variables.insert(QStringLiteral("editor.word-wrap"), settings.wordWrap);
	variables.insert(QStringLiteral("editor.line-numbers"), settings.lineNumbers);
	variables.insert(QStringLiteral("editor.folding"), settings.folding);

	auto* document = window->createWidget(documentId, MainWindow::WidgetKind::Document,
		title, QString(),
		[registry, type, handler]() { return registry->build(type, handler); },
		QString(), type, creator, variables);
	if (auto* result = qobject_cast<DocumentWidget*>(document)) {
		// Обратный поиск контекста документа идёт по id, а не по objectName.
		result->setProperty("document.id", documentId);
		return result;
	}

	return nullptr;
}

void FetchApiDocument::Private::applyExternalEditorState(
	const std::shared_ptr<CommandContext>& editorContext,
	const std::shared_ptr<ContextBuffer>& buffer) {
	if (!q->context() || !widget) {
		return;
	}

	// Текст пришёл через общий буфер, который был создан для этого
	// редактора: он и есть отредактированное тело запроса.
	if (buffer) {
		widget->setBodyText(buffer->text());
	}

	if (editorContext) {
		FetchApiEditorSettings settings = widget->requestEditorSettings();
		if (editorContext->hasVariable(QStringLiteral("editor.font-size"))) {
			const int size = editorContext->variable(
				QStringLiteral("editor.font-size")).toInt();
			if (size > 0) {
				settings.fontSize = size;
			}
		}
		if (editorContext->hasVariable(QStringLiteral("editor.word-wrap"))) {
			settings.wordWrap = editorContext->variable(
				QStringLiteral("editor.word-wrap")).toBool();
		}
		if (editorContext->hasVariable(QStringLiteral("editor.line-numbers"))) {
			settings.lineNumbers = editorContext->variable(
				QStringLiteral("editor.line-numbers")).toBool();
		}
		if (editorContext->hasVariable(QStringLiteral("editor.folding"))) {
			settings.folding = editorContext->variable(
				QStringLiteral("editor.folding")).toBool();
		}
		// Язык может быть снят («Авто»): пустое значение тоже результат.
		settings.language = editorContext->variable(
			QStringLiteral("language")).toString();

		widget->setRequestEditorSettings(settings);
		requestEditorSettings = widget->requestEditorSettings();
		writeEditorSettingsToContext();
	}

	q->writeRequestToContext();
	emit q->propertiesChanged();
}

void FetchApiDocument::Private::editRequestBody() {
	if (!q->context() || !widget
		|| widget->bodyMode() != FetchApiBodyMode::Json) {
		return;
	}

	// Внешний редактор один: повторное нажатие активирует уже открытый,
	// а не создаёт ещё один документ.
	if (externalEditor) {
		auto* ui = DocumentsUiController::from(q->context());
		auto* window = ui ? ui->mainWindow() : nullptr;
		const auto editorId = externalEditor->property("document.id").toString();
		if (window && !editorId.isEmpty()) {
			window->showWidget(editorId);
		}
		return;
	}

	const auto type = selectEditorType();
	if (type.isEmpty()) {
		return;
	}

	// Общий буфер `data` в контексте fetch-api: дочерний text-editor
	// подключается к нему и правит текст на месте.
	auto buffer = std::make_shared<ContextBuffer>(widget->bodyText());
	buffer->setMimeTypes({ QStringLiteral("application/json") });
	if (!q->context()->setBuffer(QStringLiteral("data"), buffer)) {
		q->printError(q->tr("Не удалось создать буфер для внешнего редактора"));
		return;
	}

	externalEditor = createBodyDocument(type, widget->bodyText(),
		q->tr("Тело запроса"), /*linked*/ true, effectiveRequestSettings());
	if (!externalEditor) {
		q->context()->removeBuffer(QStringLiteral("data"));
		q->printError(q->tr("Не удалось открыть редактор запроса"));
		return;
	}

	if (auto* ui = DocumentsUiController::from(q->context())) {
		if (auto* window = ui->mainWindow()) {
			const auto editorId = externalEditor->property("document.id").toString();
			const auto editorContext = window->documentContext(editorId);
			if (editorContext) {
				std::weak_ptr<CommandContext> weakContext = editorContext;
				std::weak_ptr<ContextBuffer> weakBuffer = buffer;
				QObject::connect(editorContext.get(), &CommandContext::eventFired, q,
					[this, weakContext, weakBuffer](const QString& event) {
						if (event != CommandContext::documentSaveCompleteEvent()) {
							return;
						}

						const auto lockedContext = weakContext.lock();
						const auto lockedBuffer = weakBuffer.lock();
						if (lockedContext) {
							applyExternalEditorState(lockedContext, lockedBuffer);
						}
					});
			}
		}
	}
}

void FetchApiDocument::Private::copyBodyToDocument(bool response) {
	if (!widget) {
		return;
	}

	const auto type = selectEditorType();
	if (type.isEmpty()) {
		return;
	}

	const auto text = response ? widget->responseBodyText() : widget->currentBodyText();
	const auto title = response ? q->tr("Ответ fetch-api")
		: q->tr("Тело запроса fetch-api");
	const auto settings = response
		? effectiveResponseSettings() : effectiveRequestSettings();
	if (!createBodyDocument(type, text, title, /*linked*/ false, settings)) {
		q->printError(q->tr("Не удалось открыть документ"));
	}
}

QList<PropertyData> FetchApiDocument::Private::requestProperties() const {
	QList<PropertyData> result;
	if (!widget) {
		return result;
	}

	PropertyData handler;
	handler.id = kHandlerProperty;
	handler.label = q->tr("Тип запроса");
	handler.type = PropertyType::Combo;
	handler.comboOptions = { handlerTitle(FetchApiHandlerType::Rest) };
	handler.value = handlerTitle(widget->handler());
	handler.tooltip = q->tr("Тип обработчика запроса. Сейчас реализован только REST.");
	result << handler;

	PropertyData policy;
	policy.id = kSslPolicyProperty;
	policy.label = q->tr("Политика TLS");
	policy.type = PropertyType::Combo;
	policy.comboOptions = {
		sslPolicyTitle(FetchApiSslPolicy::Strict),
		sslPolicyTitle(FetchApiSslPolicy::TrustCustomCa),
		sslPolicyTitle(FetchApiSslPolicy::IgnoreErrors),
	};
	policy.value = sslPolicyTitle(widget->sslPolicy());
	policy.tooltip = q->tr("Strict — проверять сертификаты, Trust custom CA — "
		"доверять только указанному файлу, Ignore errors — не проверять TLS.");
	result << policy;

	PropertyData caFile;
	caFile.id = kSslCaFileProperty;
	caFile.label = q->tr("Файл CA-сертификата");
	caFile.type = PropertyType::PathFile;
	caFile.value = widget->caFile();
	caFile.fileFilter = q->tr("Сертификаты (*.pem *.crt *.cer *.der);;Все файлы (*.*)");
	caFile.tooltip = q->tr("Используется при политике «Trust custom CA».");
	result << caFile;

	// Тайм-ауты: 0 — ждать бесконечно. Ответ и подключение настраиваются
	// отдельно, потому что подключение ограничивается своим таймером.
	PropertyData timeout;
	timeout.id = kTimeoutProperty;
	timeout.label = q->tr("Тайм-аут ответа, мс");
	timeout.type = PropertyType::Number;
	timeout.value = widget->timeoutMs();
	timeout.defaultValue = -1;
	timeout.minVal = -1;
	timeout.maxVal = kTimeoutMaxValue;
	timeout.step = kTimeoutStep;
	timeout.tooltip = q->tr("Сколько ждать ответ сервера. 0 — бесконечно, "
		"−1 — значение из настроек приложения.");
	result << timeout;

	PropertyData connectionTimeout;
	connectionTimeout.id = kConnectionTimeoutProperty;
	connectionTimeout.label = q->tr("Тайм-аут подключения, мс");
	connectionTimeout.type = PropertyType::Number;
	connectionTimeout.value = widget->connectionTimeoutMs();
	connectionTimeout.defaultValue = -1;
	connectionTimeout.minVal = -1;
	connectionTimeout.maxVal = kTimeoutMaxValue;
	connectionTimeout.step = kTimeoutStep;
	connectionTimeout.tooltip = q->tr("Сколько ждать установления соединения. "
		"0 — бесконечно, −1 — значение из настроек приложения.");
	result << connectionTimeout;

	PropertyData verbose;
	verbose.id = kVerboseProperty;
	verbose.label = q->tr("Подробный лог запросов");
	verbose.type = PropertyType::Boolean;
	verbose.value = widget->verbose();
	verbose.tooltip = q->tr("Выводить в консоль собранный запрос и заголовки ответа.");
	result << verbose;

	return result;
}

QList<QPair<QString, QString>> FetchApiDocument::Private::languageItems() const {
	QList<QPair<QString, QString>> result;
	const auto context = q->context();
	auto* controller = context ? context->commandController() : nullptr;
	auto* services = controller ? controller->services() : nullptr;
	auto* languages = services ? services->get<LanguageService>() : nullptr;
	if (!languages) {
		return result;
	}

	for (const auto* language : languages->languages()) {
		const auto& info = language->info;
		if (info.mimeType.isEmpty()) {
			continue;
		}
		result.append({ info.id, info.name.isEmpty() ? info.id : info.name });
	}

	std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
		return QString::localeAwareCompare(left.second, right.second) < 0;
	});
	return result;
}

QString FetchApiDocument::Private::languageTitle(const QString& id) const {
	for (const auto& [languageId, title] : languageItems()) {
		if (languageId == id) {
			return title;
		}
	}

	return id;
}

QString FetchApiDocument::Private::languageId(const QString& title) const {
	for (const auto& [id, languageTitle] : languageItems()) {
		if (languageTitle == title) {
			return id;
		}
	}

	return title;
}

QList<PropertyData> FetchApiDocument::Private::requestEditorProperties() const {
	QList<PropertyData> result;
	if (!widget) {
		return result;
	}

	// До привязки контекста значения ещё не загружены: показываем те, с
	// которыми редакторы созданы.
	const FetchApiEditorSettings current = requestEditorSettings.fontSize > 0
		? requestEditorSettings : widget->requestEditorSettings();

	// Порядок параметров — от общего вида к деталям; группа целиком
	// относится к редактору запроса.
	PropertyData fontSize;
	fontSize.id = kRequestFontSizeProperty;
	fontSize.label = q->tr("Размер шрифта");
	fontSize.type = PropertyType::Number;
	fontSize.value = current.fontSize;
	fontSize.defaultValue = current.fontSize;
	fontSize.minVal = kEditorFontSizeMin;
	fontSize.maxVal = kEditorFontSizeMax;
	fontSize.step = 1;
	fontSize.tooltip = q->tr("Размер шрифта редактора запроса, пункты.");
	result << fontSize;

	PropertyData wordWrap;
	wordWrap.id = kRequestWordWrapProperty;
	wordWrap.label = q->tr("Перенос строк");
	wordWrap.type = PropertyType::Boolean;
	wordWrap.value = current.wordWrap;
	wordWrap.tooltip = q->tr("Переносить длинные строки в теле, заголовках, "
		"параметрах и формах запроса.");
	result << wordWrap;

	PropertyData lineNumbers;
	lineNumbers.id = kRequestLineNumbersProperty;
	lineNumbers.label = q->tr("Номера строк");
	lineNumbers.type = PropertyType::Boolean;
	lineNumbers.value = current.lineNumbers;
	lineNumbers.tooltip = q->tr("Показывать номера строк в теле запроса.");
	result << lineNumbers;

	PropertyData language;
	language.id = kRequestLanguageProperty;
	language.label = q->tr("Язык подсветки");
	language.type = PropertyType::Combo;
	language.comboOptions = { q->tr("Авто") };
	for (const auto& [id, title] : languageItems()) {
		language.comboOptions << title;
	}
	language.value = current.language.isEmpty()
		? q->tr("Авто") : languageTitle(current.language);
	language.tooltip = q->tr("Язык подсветки тела запроса. «Авто» — по режиму тела.");
	result << language;

	PropertyData folding;
	folding.id = kRequestFoldingProperty;
	folding.label = q->tr("Сворачивать блоки");
	folding.type = PropertyType::Boolean;
	folding.value = current.folding;
	folding.tooltip = q->tr("Сворачивать блоки языка в теле запроса.");
	result << folding;

	return result;
}

QList<PropertyData> FetchApiDocument::Private::responseEditorProperties() const {
	QList<PropertyData> result;
	if (!widget) {
		return result;
	}

	const FetchApiEditorSettings current = responseEditorSettings.fontSize > 0
		? responseEditorSettings : widget->responseEditorSettings();

	// Тот же набор и порядок, что у редактора запроса.
	PropertyData fontSize;
	fontSize.id = kResponseFontSizeProperty;
	fontSize.label = q->tr("Размер шрифта");
	fontSize.type = PropertyType::Number;
	fontSize.value = current.fontSize;
	fontSize.defaultValue = current.fontSize;
	fontSize.minVal = kEditorFontSizeMin;
	fontSize.maxVal = kEditorFontSizeMax;
	fontSize.step = 1;
	fontSize.tooltip = q->tr("Размер шрифта редактора ответа, пункты.");
	result << fontSize;

	PropertyData wordWrap;
	wordWrap.id = kResponseWordWrapProperty;
	wordWrap.label = q->tr("Перенос строк");
	wordWrap.type = PropertyType::Boolean;
	wordWrap.value = current.wordWrap;
	wordWrap.tooltip = q->tr("Переносить длинные строки в теле ответа.");
	result << wordWrap;

	PropertyData lineNumbers;
	lineNumbers.id = kResponseLineNumbersProperty;
	lineNumbers.label = q->tr("Номера строк");
	lineNumbers.type = PropertyType::Boolean;
	lineNumbers.value = current.lineNumbers;
	lineNumbers.tooltip = q->tr("Показывать номера строк в теле ответа.");
	result << lineNumbers;

	PropertyData language;
	language.id = kResponseLanguageProperty;
	language.label = q->tr("Язык подсветки");
	language.type = PropertyType::Combo;
	language.comboOptions = { q->tr("Авто") };
	for (const auto& [id, title] : languageItems()) {
		language.comboOptions << title;
	}
	language.value = current.language.isEmpty()
		? q->tr("Авто") : languageTitle(current.language);
	language.tooltip = q->tr("Язык подсветки ответа. «Авто» — по Content-Type.");
	result << language;

	PropertyData folding;
	folding.id = kResponseFoldingProperty;
	folding.label = q->tr("Сворачивать блоки");
	folding.type = PropertyType::Boolean;
	folding.value = current.folding;
	folding.tooltip = q->tr("Сворачивать блоки языка в теле ответа.");
	result << folding;

	return result;
}

std::optional<QVariant> FetchApiDocument::Private::contextSetting(
	const QString& name) const {
	const auto ctx = q->context();
	if (!ctx || !ctx->hasVariable(name)) {
		return std::nullopt;
	}

	const auto value = ctx->variable(name);
	// Пустая строка — то же, что отсутствие значения: действует умолчание.
	if (value.metaType().id() == QMetaType::QString
		&& value.toString().isEmpty()) {
		return std::nullopt;
	}

	return value;
}

void FetchApiDocument::Private::loadEditorSettings() {
	if (!widget) {
		return;
	}

	const auto ctx = q->context();
	const auto option = [&ctx](const char* name, const QVariant& fallback) {
		return ctx ? ctx->variable(QString::fromLatin1(name), fallback) : fallback;
	};

	// Значения `documents.text.*` — те же, что применяет обычный text-editor
	// при открытии документа. У FetchApi нет файла и кодировки, поэтому
	// берутся общие параметры отображения: перенос, шрифт и ширина таба.
	FetchApiEditorSettings request = widget->requestEditorSettings();
	request.wordWrap = option(SystemOptions::kDocumentsTextWordWrap,
		request.wordWrap).toBool();
	// Ширина табуляции — глобальная настройка редакторов, а не параметр
	// конкретного редактора FetchApi.
	request.tabWidth = qMax(1, option(SystemOptions::kDocumentsTextTabSpaces,
		request.tabWidth).toInt());
	const int fontSize = option(SystemOptions::kDocumentsTextFontSize, 0).toInt();
	if (fontSize > 0) {
		request.fontSize = fontSize;
	}

	// Параметры редактора — переменные контекста. Если переменной нет или
	// она пустая, действуют умолчания, вычисленные выше.
	if (const auto value = contextSetting(kRequestEditorWordWrap)) {
		request.wordWrap = value->toBool();
	}
	if (const auto value = contextSetting(kRequestEditorFontSize)) {
		const int size = value->toInt();
		if (size > 0) {
			request.fontSize = size;
		}
	}
	if (const auto value = contextSetting(kRequestEditorLineNumbers)) {
		request.lineNumbers = value->toBool();
	}
	if (const auto value = contextSetting(kRequestEditorFolding)) {
		request.folding = value->toBool();
	}
	if (const auto value = contextSetting(kRequestEditorLanguage)) {
		request.language = value->toString();
	}
	widget->setRequestEditorSettings(request);
	requestEditorSettings = widget->requestEditorSettings();

	// Ответ показывается тем же text-editor: набор параметров совпадает с
	// запросом, включая номера строк. Пользователь может настроить их
	// независимо, но стартуют оба одинаково.
	FetchApiEditorSettings response = widget->responseEditorSettings();
	response.wordWrap = requestEditorSettings.wordWrap;
	response.tabWidth = requestEditorSettings.tabWidth;
	response.lineNumbers = requestEditorSettings.lineNumbers;
	response.folding = requestEditorSettings.folding;
	response.language = requestEditorSettings.language;
	if (fontSize > 0) {
		response.fontSize = fontSize;
	}
	if (const auto value = contextSetting(kResponseEditorWordWrap)) {
		response.wordWrap = value->toBool();
	}
	if (const auto value = contextSetting(kResponseEditorFontSize)) {
		const int size = value->toInt();
		if (size > 0) {
			response.fontSize = size;
		}
	}
	if (const auto value = contextSetting(kResponseEditorLineNumbers)) {
		response.lineNumbers = value->toBool();
	}
	if (const auto value = contextSetting(kResponseEditorFolding)) {
		response.folding = value->toBool();
	}
	if (const auto value = contextSetting(kResponseEditorLanguage)) {
		response.language = value->toString();
	}
	widget->setResponseEditorSettings(response);
	responseEditorSettings = widget->responseEditorSettings();

	// Умолчания тоже становятся переменными: порождаемый документ получает
	// готовый набор, а не пустоту.
	writeEditorSettingsToContext();
}

void FetchApiDocument::Private::writeEditorSettingsToContext() {
	if (!q->context() || !widget) {
		return;
	}

	const auto write = [this](const QString& name, const QVariant& value) {
		q->setDocumentVariable(name, value);
	};

	write(kRequestEditorFontSize, requestEditorSettings.fontSize);
	write(kRequestEditorWordWrap, requestEditorSettings.wordWrap);
	write(kRequestEditorLineNumbers, requestEditorSettings.lineNumbers);
	write(kRequestEditorFolding, requestEditorSettings.folding);
	write(kRequestEditorLanguage, requestEditorSettings.language);

	write(kResponseEditorFontSize, responseEditorSettings.fontSize);
	write(kResponseEditorWordWrap, responseEditorSettings.wordWrap);
	write(kResponseEditorLineNumbers, responseEditorSettings.lineNumbers);
	write(kResponseEditorFolding, responseEditorSettings.folding);
	write(kResponseEditorLanguage, responseEditorSettings.language);
}

FetchApiEditorSettings FetchApiDocument::Private::effectiveRequestSettings() const {
	FetchApiEditorSettings settings = requestEditorSettings;
	if (settings.language.isEmpty() && widget) {
		// «Авто»: передаём внешнему редактору фактически выбранный язык
		// (например, JSON для тела запроса).
		settings.language = widget->requestHighlightLanguage();
	}

	return settings;
}

FetchApiEditorSettings FetchApiDocument::Private::effectiveResponseSettings() const {
	FetchApiEditorSettings settings = responseEditorSettings;
	if (settings.language.isEmpty() && widget) {
		settings.language = widget->responseHighlightLanguage();
	}

	return settings;
}

QWidget* FetchApiDocument::Private::createRequestPropertiesEditor(QWidget* parent) {
	auto* properties = new PropertiesListWidget(parent);
	properties->setObjectName(QStringLiteral("FetchRequestProperties"));
	properties->setHeaderVisible(false);
	properties->setScrollable(false);
	properties->setProperties(requestProperties());

	connect(properties, &PropertiesListWidget::propertyChanged, q,
		[this](const QString& id, const QVariant& value) {
			applyRequestProperty(id, value);
		});

	return properties;
}

QWidget* FetchApiDocument::Private::createRequestEditorPropertiesEditor(QWidget* parent) {
	auto* properties = new PropertiesListWidget(parent);
	properties->setObjectName(QStringLiteral("FetchRequestEditorProperties"));
	properties->setHeaderVisible(false);
	properties->setScrollable(false);
	properties->setProperties(requestEditorProperties());

	connect(properties, &PropertiesListWidget::propertyChanged, q,
		[this](const QString& id, const QVariant& value) {
			applyRequestEditorProperty(id, value);
		});

	return properties;
}

QWidget* FetchApiDocument::Private::createResponseEditorPropertiesEditor(QWidget* parent) {
	auto* properties = new PropertiesListWidget(parent);
	properties->setObjectName(QStringLiteral("FetchResponseEditorProperties"));
	properties->setHeaderVisible(false);
	properties->setScrollable(false);
	properties->setProperties(responseEditorProperties());

	connect(properties, &PropertiesListWidget::propertyChanged, q,
		[this](const QString& id, const QVariant& value) {
			applyResponseEditorProperty(id, value);
		});

	return properties;
}

void FetchApiDocument::Private::applyRequestProperty(const QString& id, const QVariant& value) {
	if (!widget) {
		return;
	}

	if (id == kHandlerProperty) {
		const auto handler = From<FetchApiHandlerType>::from(value.toString());
		if (!handler) {
			return;
		}

		widget->setHandler(*handler);
		writeContextVariable(FetchApiVariables::kHandler,
			Format<FetchApiHandlerType>::format(*handler));
		return;
	}

	if (id == kSslPolicyProperty) {
		const auto policy = sslPolicyFromTitle(value.toString());
		if (!policy) {
			return;
		}

		widget->setSslPolicy(*policy);
		writeContextVariable(FetchApiVariables::kSslPolicy,
			Format<FetchApiSslPolicy>::format(*policy));
		return;
	}

	if (id == kSslCaFileProperty) {
		widget->setCaFile(value.toString());
		writeContextVariable(FetchApiVariables::kSslCaFile, value.toString());
		return;
	}

	if (id == kTimeoutProperty) {
		widget->setTimeoutMs(value.toInt());
		writeContextVariable(FetchApiVariables::kTimeoutMs, widget->timeoutMs());
		return;
	}

	if (id == kConnectionTimeoutProperty) {
		widget->setConnectionTimeoutMs(value.toInt());
		writeContextVariable(FetchApiVariables::kConnectionTimeoutMs,
			widget->connectionTimeoutMs());
		return;
	}

	if (id == kVerboseProperty) {
		widget->setVerbose(value.toBool());
		writeContextVariable(FetchApiVariables::kVerbose, widget->verbose());
	}
}

void FetchApiDocument::Private::applyRequestEditorProperty(const QString& id,
	const QVariant& value) {
	if (!widget) {
		return;
	}

	if (id == kRequestWordWrapProperty) {
		requestEditorSettings.wordWrap = value.toBool();
	}
	else if (id == kRequestFontSizeProperty) {
		requestEditorSettings.fontSize = value.toInt();
	}
	else if (id == kRequestLineNumbersProperty) {
		requestEditorSettings.lineNumbers = value.toBool();
	}
	else if (id == kRequestLanguageProperty) {
		const auto title = value.toString();
		requestEditorSettings.language = title == q->tr("Авто")
			? QString() : languageId(title);
	}
	else if (id == kRequestFoldingProperty) {
		requestEditorSettings.folding = value.toBool();
	}
	else {
		return;
	}

	widget->setRequestEditorSettings(requestEditorSettings);
	requestEditorSettings = widget->requestEditorSettings();
	writeEditorSettingsToContext();
}

void FetchApiDocument::Private::applyResponseEditorProperty(const QString& id,
	const QVariant& value) {
	if (!widget) {
		return;
	}

	if (id == kResponseWordWrapProperty) {
		responseEditorSettings.wordWrap = value.toBool();
	}
	else if (id == kResponseFontSizeProperty) {
		responseEditorSettings.fontSize = value.toInt();
	}
	else if (id == kResponseLineNumbersProperty) {
		responseEditorSettings.lineNumbers = value.toBool();
	}
	else if (id == kResponseLanguageProperty) {
		const auto title = value.toString();
		responseEditorSettings.language = title == q->tr("Авто")
			? QString() : languageId(title);
	}
	else if (id == kResponseFoldingProperty) {
		responseEditorSettings.folding = value.toBool();
	}
	else {
		return;
	}

	widget->setResponseEditorSettings(responseEditorSettings);
	responseEditorSettings = widget->responseEditorSettings();
	writeEditorSettingsToContext();
}

void FetchApiDocument::applyContextToWidget() {
	if (!context() || !d->widget) {
		return;
	}

	d->applying = true;

	if (hasVariable(FetchApiVariables::kMethod)) {
		if (const auto method = methodFromContext(variable(FetchApiVariables::kMethod))) {
			d->widget->setMethod(*method);
		}
	}

	// Введённый адрес — стандартная переменная `title`: по ней называется
	// вкладка, и она не меняется от добавленных параметров. Именно `title`
	// входит в набор восстановления (`restoreVariables`). `location` —
	// вычисляемый документом собранный адрес; его читаем только как запасной
	// вариант для документа, созданного старым способом с одним `location`.
	if (hasVariable(FetchApiVariables::kTitle)) {
		d->widget->setLocation(variable(FetchApiVariables::kTitle).toString());
	}
	else if (hasVariable(FetchApiVariables::kLocation)) {
		d->widget->setLocation(variable(FetchApiVariables::kLocation).toString());
	}

	// Тело запроса: режим и данные всех режимов — независимые переменные.
	// Отсутствие `body-mode` (старые узлы) означает JSON.
	if (hasVariable(FetchApiVariables::kBodyMode)) {
		if (const auto mode = From<FetchApiBodyMode>::from(
			variable(FetchApiVariables::kBodyMode).toString())) {
			d->widget->setBodyMode(*mode);
		}
	}
	else {
		d->widget->setBodyMode(FetchApiBodyMode::Json);
	}

	if (hasVariable(FetchApiVariables::kBody)) {
		d->widget->setBodyText(variable(FetchApiVariables::kBody).toString());
	}
	if (hasVariable(FetchApiVariables::kBodyForm)) {
		d->widget->setFormBodyFormatted(
			variable(FetchApiVariables::kBodyForm).toString());
	}
	if (hasVariable(FetchApiVariables::kBodyMultipart)) {
		d->widget->setMultipartBodyFormatted(
			variable(FetchApiVariables::kBodyMultipart).toString());
	}

	if (hasVariable(FetchApiVariables::kParams)) {
		d->widget->setParametersFormatted(
			variable(FetchApiVariables::kParams).toString());
	}
	else if (hasVariable(FetchApiVariables::kParamsAlias)) {
		d->widget->setParametersFormatted(
			variable(FetchApiVariables::kParamsAlias).toString());
	}

	// `headers` при привязке контекста — заголовки запроса. После ответа
	// в этой же переменной живут заголовки ответа (требование модуля),
	// поэтому обратная синхронизация по ней ниже не выполняется.
	if (hasVariable(FetchApiVariables::kHeaders)) {
		d->widget->setHeadersFormatted(
			variable(FetchApiVariables::kHeaders).toString());
	}

	if (hasVariable(FetchApiVariables::kSslPolicy)) {
		if (const auto policy = sslPolicyFromContext(
			variable(FetchApiVariables::kSslPolicy))) {
			d->widget->setSslPolicy(*policy);
		}
	}

	if (hasVariable(FetchApiVariables::kSslCaFile)) {
		d->widget->setCaFile(variable(FetchApiVariables::kSslCaFile).toString());
	}

	if (hasVariable(FetchApiVariables::kHandler)) {
		if (const auto handler = handlerFromContext(
			variable(FetchApiVariables::kHandler))) {
			d->widget->setHandler(*handler);
		}
	}

	if (hasVariable(FetchApiVariables::kTimeoutMs)) {
		d->widget->setTimeoutMs(variable(FetchApiVariables::kTimeoutMs).toInt());
	}

	if (hasVariable(FetchApiVariables::kConnectionTimeoutMs)) {
		d->widget->setConnectionTimeoutMs(
			variable(FetchApiVariables::kConnectionTimeoutMs).toInt());
	}

	if (hasVariable(FetchApiVariables::kVerbose)) {
		d->widget->setVerbose(variable(FetchApiVariables::kVerbose).toBool());
	}

	d->applying = false;
}

void FetchApiDocument::writeRequestToContext() {
	if (!context() || !d->widget || d->applying) {
		return;
	}

	// setDocumentVariable() поднимает защиту от обратной связи: применение
	// этих же значений к полям не вызовет повторную запись.
	// `title` — введённый адрес (он же имя вкладки) и участник набора
	// восстановления; `location` — вычисляемый собранный адрес запроса с
	// query-параметрами (он же подсказка вкладки), в набор восстановления не
	// входит. `body` — состояние запроса, тоже восстанавливается.
	setDocumentVariable(FetchApiVariables::kTitle, d->widget->location());
	setDocumentVariable(FetchApiVariables::kLocation, d->widget->requestUrl());
	setDocumentVariable(FetchApiVariables::kMethod,
		Format<FetchApiMethod>::format(d->widget->method()));
	// Режим и данные каждого режима пишутся всегда: переключение режима не
	// должно стирать содержимое остальных переменных.
	setDocumentVariable(FetchApiVariables::kBodyMode,
		Format<FetchApiBodyMode>::format(d->widget->bodyMode()));
	setDocumentVariable(FetchApiVariables::kBody, d->widget->bodyText());
	setDocumentVariable(FetchApiVariables::kBodyForm,
		d->widget->formBodyFormatted());
	setDocumentVariable(FetchApiVariables::kBodyMultipart,
		d->widget->multipartBodyFormatted());
	setDocumentVariable(FetchApiVariables::kParams, d->widget->parametersFormatted());
	setDocumentVariable(FetchApiVariables::kHeaders, d->widget->headersFormatted());
	setDocumentVariable(FetchApiVariables::kSslPolicy,
		Format<FetchApiSslPolicy>::format(d->widget->sslPolicy()));
	setDocumentVariable(FetchApiVariables::kHandler,
		Format<FetchApiHandlerType>::format(d->widget->handler()));
	setDocumentVariable(FetchApiVariables::kTimeoutMs, d->widget->timeoutMs());
	setDocumentVariable(FetchApiVariables::kConnectionTimeoutMs,
		d->widget->connectionTimeoutMs());
	setDocumentVariable(FetchApiVariables::kVerbose, d->widget->verbose());

	if (d->widget->sslPolicy() == FetchApiSslPolicy::TrustCustomCa) {
		setDocumentVariable(FetchApiVariables::kSslCaFile, d->widget->caFile());
	}

	// Собранный запрос (метод, итоговый URL с query, заголовки, тело) —
	// отдельная переменная: location остаётся введённым пользователем адресом.
	setDocumentVariable(FetchApiVariables::kRequest, d->widget->requestJson());
}

void FetchApiDocument::flushDocumentVariables() {
	writeRequestToContext();
}

void FetchApiDocument::onRequestFinished(const FetchApiResult& result) {
	if (auto context = this->context()) {
		// data, content-type, headers, status-code, error, ...
		result.applyToContext(*context);
	}

	// Подсказка вкладки — стандартная переменная `location` (собранный адрес
	// запроса); на самом документе tooltip не выставляется.

	emit requestCompleted(result);
	emit propertiesChanged();
}

void FetchApiDocument::printError(const QString& message) {
	if (auto context = this->context()) {
		if (auto* controller = context->commandController()) {
			controller->printError(QStringLiteral("fetch-api: %1").arg(message));
		}
	}
}

void FetchApiDocument::onContextAttached() {
	d->syncTaskSubscription();
	d->applyServices();

	// Параметры встроенных text-editor'ов — значения `documents.text.*` (как
	// у обычного text-editor): применяются до заполнения полей запроса.
	d->loadEditorSettings();

	// Стандартные имена запроса: `title` — введённый адрес, `location` —
	// собранный адрес с query. `url` — второе имя адреса ответа, поэтому оно
	// тоже видно в списке переменных документа с самого начала.
	if (const auto ctx = context()) {
		ctx->setVariableAlias(FetchApiVariables::kUrlLegacy,
			FetchApiVariables::kResponseUrl);
	}

	applyContextToWidget();

	// Состояние запроса записывается сразу: у только что созданного документа
	// в контексте уже есть `title`, `body`, `location` и остальные
	// переменные, а не только те, что передал диалог создания.
	writeRequestToContext();
}

void FetchApiDocument::onGlobalTextFontChanged(int fontSize, const QString& fontFamily,
	bool initial) {
	DocumentWidget::onGlobalTextFontChanged(fontSize, fontFamily, initial);
	if (!d->widget) {
		return;
	}

	if (fontSize > 0) {
		d->requestEditorSettings.fontSize = fontSize;
		d->responseEditorSettings.fontSize = fontSize;
	}
	else if (!initial) {
		const int systemSize = QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize();
		d->requestEditorSettings.fontSize = systemSize;
		d->responseEditorSettings.fontSize = systemSize;
	}
	d->requestEditorSettings.fontFamily = fontFamily;
	d->responseEditorSettings.fontFamily = fontFamily;
	d->widget->setRequestEditorSettings(d->requestEditorSettings);
	d->widget->setResponseEditorSettings(d->responseEditorSettings);
	d->writeEditorSettingsToContext();
	emit propertiesChanged();
}

void FetchApiDocument::onContextVariableChanged(const QString& name,
	const QVariant& value) {
	if (!d->widget) {
		return;
	}

	const bool request = name.startsWith(QStringLiteral("request-editor."));
	const bool response = name.startsWith(QStringLiteral("response-editor."));
	if (!request && !response) {
		return;
	}

	FetchApiEditorSettings settings = request
		? d->requestEditorSettings : d->responseEditorSettings;
	const auto suffix = name.mid(name.indexOf(QLatin1Char('.')) + 1);
	bool changed = false;

	if (suffix == QStringLiteral("font-size")) {
		const int size = value.toInt();
		if (size > 0 && settings.fontSize != size) {
			settings.fontSize = size;
			changed = true;
		}
	}
	else if (suffix == QStringLiteral("word-wrap")) {
		const bool enabled = value.toBool();
		if (settings.wordWrap != enabled) {
			settings.wordWrap = enabled;
			changed = true;
		}
	}
	else if (suffix == QStringLiteral("line-numbers")) {
		const bool enabled = value.toBool();
		if (settings.lineNumbers != enabled) {
			settings.lineNumbers = enabled;
			changed = true;
		}
	}
	else if (suffix == QStringLiteral("folding")) {
		const bool enabled = value.toBool();
		if (settings.folding != enabled) {
			settings.folding = enabled;
			changed = true;
		}
	}
	else if (suffix == QStringLiteral("language")) {
		const auto language = value.toString();
		if (settings.language != language) {
			settings.language = language;
			changed = true;
		}
	}

	if (!changed) {
		return;
	}

	if (request) {
		d->widget->setRequestEditorSettings(settings);
		d->requestEditorSettings = d->widget->requestEditorSettings();
	}
	else {
		d->widget->setResponseEditorSettings(settings);
		d->responseEditorSettings = d->widget->responseEditorSettings();
	}
}

void FetchApiDocument::applyDocumentVariable(const QString& name, const QVariant& value) {
	if (!d->widget) {
		return;
	}

	// Поля обновляются без обратной записи в контекст: как только меняется
	// переменная контекста, applyDocumentVariable() ставит защиту, и
	// writeRequestToContext() её не обходит.
	d->applying = true;
	struct ApplyingGuard {
		bool& flag;
		~ApplyingGuard() {
			flag = false;
		}
	} guard{ d->applying };

	if (name == QLatin1String(FetchApiVariables::kTitle)) {
		d->widget->setLocation(value.toString());
		// Поля обновлены внутри защиты applying: собранный адрес пишем сами.
		setDocumentVariable(FetchApiVariables::kLocation, d->widget->requestUrl());
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kLocation)) {
		// `location` — вычисляемая переменная (собранный адрес с query).
		// В набор восстановления она не входит, адрес строки ввода задаёт
		// `title`, поэтому внешнее изменение `location` поле не переписывает.
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kMethod)) {
		if (const auto method = methodFromContext(value)) {
			d->widget->setMethod(*method);
		}
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kBodyMode)) {
		if (const auto mode = From<FetchApiBodyMode>::from(value.toString())) {
			d->widget->setBodyMode(*mode);
		}
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kBody)) {
		d->widget->setBodyText(value.toString());
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kBodyForm)) {
		d->widget->setFormBodyFormatted(value.toString());
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kBodyMultipart)) {
		d->widget->setMultipartBodyFormatted(value.toString());
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kParams)
		|| name == QLatin1String(FetchApiVariables::kParamsAlias)) {
		d->widget->setParametersFormatted(value.toString());
		// `params` и вычисляемый `location` синхронизированы с полями: иначе
		// после восстановления или внешней правки `location` хранил бы адрес
		// без новых query-параметров (или адрес, собранный до их применения).
		setDocumentVariable(FetchApiVariables::kParams,
			d->widget->parametersFormatted());
		setDocumentVariable(FetchApiVariables::kLocation, d->widget->requestUrl());
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kHeaders)) {
		d->widget->setHeadersFormatted(value.toString());
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kSslPolicy)) {
		if (const auto policy = sslPolicyFromContext(value)) {
			d->widget->setSslPolicy(*policy);
		}
		emit propertiesChanged();
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kSslCaFile)) {
		d->widget->setCaFile(value.toString());
		emit propertiesChanged();
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kHandler)) {
		if (const auto handler = handlerFromContext(value)) {
			d->widget->setHandler(*handler);
		}
		emit propertiesChanged();
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kTimeoutMs)) {
		d->widget->setTimeoutMs(value.toInt());
		emit propertiesChanged();
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kConnectionTimeoutMs)) {
		d->widget->setConnectionTimeoutMs(value.toInt());
		emit propertiesChanged();
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kVerbose)) {
		d->widget->setVerbose(value.toBool());
		emit propertiesChanged();
		return;
	}
}

QWidget* FetchApiDocument::createPropertiesEditor(QWidget* parent) {
	auto* editor = DocumentWidget::createPropertiesEditor(parent);
	auto* form = qobject_cast<QFormLayout*>(editor->layout());
	if (!form || !d->widget) {
		return editor;
	}

	// Адрес показывается сокращённо: длинный URL не растягивает панель
	// свойств, полный адрес доступен в подсказке и по кнопке копирования.
	d->requestField = new ElidedPathField(editor);
	d->requestField->setObjectName(QStringLiteral("FetchRequestLocation"));
	d->requestField->setHint(tr("Полный адрес запроса"));
	d->requestField->setText(QStringLiteral("%1 %2")
		.arg(Format<FetchApiMethod>::format(d->widget->method()),
			d->widget->location()));

	auto* statusLabel = new QLabel(QStringLiteral("—"), editor);
	auto* timeLabel = new QLabel(QStringLiteral("—"), editor);
	auto* sizeLabel = new QLabel(QStringLiteral("—"), editor);

	// Получатель — сама метка: связь исчезнет вместе с панелью свойств.
	connect(this, &FetchApiDocument::requestCompleted, statusLabel,
		[statusLabel, timeLabel, sizeLabel](const FetchApiResult& result) {
			statusLabel->setText(result.statusCode > 0
				? QStringLiteral("%1 %2").arg(result.statusCode).arg(result.statusText)
				: FetchApiDocument::tr("Ошибка"));
			timeLabel->setText(QStringLiteral("%1 ms").arg(result.elapsedMs));
			sizeLabel->setText(QStringLiteral("%1 B").arg(result.size));
		});

	form->insertRow(0, tr("Запрос:"), d->requestField);
	form->addRow(tr("Статус:"), statusLabel);
	form->addRow(tr("Время:"), timeLabel);
	form->addRow(tr("Размер:"), sizeLabel);
	return editor;
}

QList<DocumentPropertyGroup> FetchApiDocument::createPropertyGroups(QWidget* parent) {
	DocumentPropertyGroup request;
	request.id = kRequestGroup;
	request.title = tr("Параметры отправки");
	request.editor = d->createRequestPropertiesEditor(parent);
	// Все группы параметров FetchApi свёрнуты по умолчанию: состояния
	// документа под рукой в полях, а настройки раскрываются по мере нужды.
	request.expanded = false;

	// Параметры встроенных text-editor'ов — отдельная группа на каждый
	// редактор: у запроса и ответа они независимы. Группы свёрнуты по
	// умолчанию, чтобы длинный список не занимал панель «Свойства».
	DocumentPropertyGroup requestEditor;
	requestEditor.id = kRequestEditorGroup;
	requestEditor.title = tr("Параметры редактора запроса");
	requestEditor.editor = d->createRequestEditorPropertiesEditor(parent);
	requestEditor.expanded = false;

	DocumentPropertyGroup responseEditor;
	responseEditor.id = kResponseEditorGroup;
	responseEditor.title = tr("Параметры редактора ответа");
	responseEditor.editor = d->createResponseEditorPropertiesEditor(parent);
	responseEditor.expanded = false;

	return { request, requestEditor, responseEditor };
}

void FetchApiDocument::refresh() {
	d->applyServices();
	applyContextToWidget();
	if (context() && d->widget) {
		setDocumentVariable(FetchApiVariables::kLocation, d->widget->requestUrl());
	}
}

bool FetchApiDocument::save() {
	// Состояние запроса живёт в контексте и не требует отдельного сохранения.
	return true;
}
