#include "Content/FetchApiModule/documents/fetch_api_document.h"
#include "Content/FetchApiModule/models/fetch_opt.h"
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/FetchApiModule/services/fetch_service.h"
#include "Content/FetchApiModule/widgets/fetch_api_widget.h"

#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/properties/elided_path_field.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/system_options/system_option.h"
#include "Libs/Engine/services/services_registry.h"

#include <QFormLayout>
#include <QKeySequence>
#include <QLabel>
#include <QShortcut>
#include <QVBoxLayout>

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

/// Свойства редактора запроса.
const QString kRequestWordWrapProperty = QStringLiteral("request-wordwrap");
const QString kRequestFontSizeProperty = QStringLiteral("request-font-size");
const QString kRequestTabWidthProperty = QStringLiteral("request-tab-width");

/// Свойства редактора ответа.
const QString kResponseWordWrapProperty = QStringLiteral("response-wordwrap");
const QString kResponseFontSizeProperty = QStringLiteral("response-font-size");
const QString kResponseTabWidthProperty = QStringLiteral("response-tab-width");
const QString kResponseLineNumbersProperty = QStringLiteral("response-line-numbers");

/// Пределы параметров редактора.
constexpr double kEditorFontSizeMin = 6;
constexpr double kEditorFontSizeMax = 72;
constexpr double kEditorTabWidthMin = 1;
constexpr double kEditorTabWidthMax = 16;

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
	ElidedPathField* requestField = nullptr;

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
	void applyRequestProperty(const QString& id, const QVariant& value);
	void applyRequestEditorProperty(const QString& id, const QVariant& value);
	void applyResponseEditorProperty(const QString& id, const QVariant& value);
	/// Читает значения `documents.text.*` из контекста и применяет их к
	/// редакторам запроса и ответа.
	void loadEditorSettings();
	void writeContextVariable(const char* name, const QVariant& value);
	/// Подключает сервисы, которые виджет берёт из контекста: подсветку
	/// (язык ответа) и справочник известных заголовков.
	void applyServices();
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
	connect(d->ribbon, &DocumentRibbon::propertiesRequested, this,
		[this](const QString& groupId) {
			showProperties(groupId);
		});

	// Лента документа по умолчанию свёрнута: она занимает вертикальное
	// место, а её действия остаются доступны через кнопку-переключатель в
	// правом углу и горячую клавишу Ctrl+Enter.
	d->ribbon->setCollapsed(true);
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
	});
	connect(d->widget, &FetchApiWidget::requestFailed, this,
		[this](const QString& message) {
			if (d->sendButton) {
				d->sendButton->setEnabled(true);
			}
			printError(message);
		});
}

FetchApiDocument::~FetchApiDocument() = default;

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

QList<PropertyData> FetchApiDocument::Private::requestEditorProperties() const {
	QList<PropertyData> result;
	if (!widget) {
		return result;
	}

	// До привязки контекста значения ещё не загружены: показываем те, с
	// которыми редакторы созданы.
	const FetchApiEditorSettings current = requestEditorSettings.fontSize > 0
		? requestEditorSettings : widget->requestEditorSettings();

	PropertyData wordWrap;
	wordWrap.id = kRequestWordWrapProperty;
	wordWrap.label = q->tr("Перенос строк");
	wordWrap.type = PropertyType::Boolean;
	wordWrap.value = current.wordWrap;
	wordWrap.tooltip = q->tr("Переносить длинные строки в теле, заголовках и "
		"параметрах запроса.");
	result << wordWrap;

	PropertyData fontSize;
	fontSize.id = kRequestFontSizeProperty;
	fontSize.label = q->tr("Размер шрифта");
	fontSize.type = PropertyType::Number;
	fontSize.value = current.fontSize;
	fontSize.defaultValue = current.fontSize;
	fontSize.minVal = kEditorFontSizeMin;
	fontSize.maxVal = kEditorFontSizeMax;
	fontSize.step = 1;
	fontSize.tooltip = q->tr("Размер шрифта редакторов запроса, пункты.");
	result << fontSize;

	PropertyData tabWidth;
	tabWidth.id = kRequestTabWidthProperty;
	tabWidth.label = q->tr("Ширина табуляции");
	tabWidth.type = PropertyType::Number;
	tabWidth.value = current.tabWidth;
	tabWidth.defaultValue = 2;
	tabWidth.minVal = kEditorTabWidthMin;
	tabWidth.maxVal = kEditorTabWidthMax;
	tabWidth.step = 1;
	tabWidth.tooltip = q->tr("Ширина табуляции и отступа в символах.");
	result << tabWidth;

	return result;
}

QList<PropertyData> FetchApiDocument::Private::responseEditorProperties() const {
	QList<PropertyData> result;
	if (!widget) {
		return result;
	}

	const FetchApiEditorSettings current = responseEditorSettings.fontSize > 0
		? responseEditorSettings : widget->responseEditorSettings();

	PropertyData wordWrap;
	wordWrap.id = kResponseWordWrapProperty;
	wordWrap.label = q->tr("Перенос строк");
	wordWrap.type = PropertyType::Boolean;
	wordWrap.value = current.wordWrap;
	wordWrap.tooltip = q->tr("Переносить длинные строки в теле ответа.");
	result << wordWrap;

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

	PropertyData tabWidth;
	tabWidth.id = kResponseTabWidthProperty;
	tabWidth.label = q->tr("Ширина табуляции");
	tabWidth.type = PropertyType::Number;
	tabWidth.value = current.tabWidth;
	tabWidth.defaultValue = 2;
	tabWidth.minVal = kEditorTabWidthMin;
	tabWidth.maxVal = kEditorTabWidthMax;
	tabWidth.step = 1;
	tabWidth.tooltip = q->tr("Ширина табуляции и отступа в символах.");
	result << tabWidth;

	PropertyData lineNumbers;
	lineNumbers.id = kResponseLineNumbersProperty;
	lineNumbers.label = q->tr("Номера строк");
	lineNumbers.type = PropertyType::Boolean;
	lineNumbers.value = current.lineNumbers;
	lineNumbers.tooltip = q->tr("Показывать номера строк в теле ответа.");
	result << lineNumbers;

	return result;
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
	request.tabWidth = qMax(1, option(SystemOptions::kDocumentsTextTabSpaces,
		request.tabWidth).toInt());
	const int fontSize = option(SystemOptions::kDocumentsTextFontSize, 0).toInt();
	if (fontSize > 0) {
		request.fontSize = fontSize;
	}
	widget->setRequestEditorSettings(request);
	requestEditorSettings = widget->requestEditorSettings();

	// Ответ показывается тем же text-editor; его параметры совпадают с
	// параметрами запроса, кроме номеров строк (в ответе их по умолчанию нет).
	// Размер шрифта применяется, только если он задан в `documents.text.*`:
	// иначе у каждого редактора остаётся собственный системный шрифт.
	FetchApiEditorSettings response = widget->responseEditorSettings();
	response.wordWrap = requestEditorSettings.wordWrap;
	response.tabWidth = requestEditorSettings.tabWidth;
	if (fontSize > 0) {
		response.fontSize = fontSize;
	}
	widget->setResponseEditorSettings(response);
	responseEditorSettings = widget->responseEditorSettings();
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
	else if (id == kRequestTabWidthProperty) {
		requestEditorSettings.tabWidth = value.toInt();
	}
	else {
		return;
	}

	widget->setRequestEditorSettings(requestEditorSettings);
	requestEditorSettings = widget->requestEditorSettings();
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
	else if (id == kResponseTabWidthProperty) {
		responseEditorSettings.tabWidth = value.toInt();
	}
	else if (id == kResponseLineNumbersProperty) {
		responseEditorSettings.lineNumbers = value.toBool();
	}
	else {
		return;
	}

	widget->setResponseEditorSettings(responseEditorSettings);
	responseEditorSettings = widget->responseEditorSettings();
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

	// Тело запроса — такое же состояние документа, как адрес и метод: оно
	// сохраняется и восстанавливается (`body` входит в набор восстановления).
	if (hasVariable(FetchApiVariables::kBody)) {
		d->widget->setBodyText(variable(FetchApiVariables::kBody).toString());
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
	setDocumentVariable(FetchApiVariables::kBody, d->widget->bodyText());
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

	if (name == QLatin1String(FetchApiVariables::kBody)) {
		d->widget->setBodyText(value.toString());
		return;
	}

	if (name == QLatin1String(FetchApiVariables::kParams)
		|| name == QLatin1String(FetchApiVariables::kParamsAlias)) {
		d->widget->setParametersFormatted(value.toString());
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
}

bool FetchApiDocument::save() {
	// Состояние запроса живёт в контексте и не требует отдельного сохранения.
	return true;
}
