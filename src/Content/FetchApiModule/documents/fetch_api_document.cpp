#include "Content/FetchApiModule/documents/fetch_api_document.h"
#include "Content/FetchApiModule/models/fetch_opt.h"
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/FetchApiModule/services/fetch_service.h"
#include "Content/FetchApiModule/widgets/fetch_api_widget.h"

#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/services/services_registry.h"

#include <QFontMetrics>
#include <QFormLayout>
#include <QLabel>
#include <QResizeEvent>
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

/// Метка с однострочным текстом, которая не растягивает панель: длинный адрес
/// обрезается по центру. Правило системы — контент документа не задаёт
/// минимальную ширину главного окна.
class ElidedLabel final : public QLabel {
public:
	explicit ElidedLabel(QWidget* parent = nullptr)
		: QLabel(parent) {
		setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	}

	void setFullText(const QString& text) {
		fullText = text;
		setToolTip(text);
		updateElidedText();
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QLabel::resizeEvent(event);
		updateElidedText();
	}

private:
	void updateElidedText() {
		QLabel::setText(fontMetrics().elidedText(fullText, Qt::ElideMiddle,
			qMax(0, width())));
	}

	QString fullText;
};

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

	/// true — документ сам обновляет виджет или контекст: обратная реакция
	/// на изменение переменных в это время не нужна.
	bool applying = false;

	QWidget* createRequestPropertiesEditor(QWidget* parent);
	QList<PropertyData> requestProperties() const;
	void applyRequestProperty(const QString& id, const QVariant& value);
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
		tr("Отправить запрос"), kRequestGroup);
	connect(d->sendButton, &RibbonButton::clicked, this, [this] {
		if (d->widget) {
			d->widget->sendRequest();
		}
	});
	connect(d->ribbon, &DocumentRibbon::propertiesRequested, this,
		[this](const QString& groupId) {
			showProperties(groupId);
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

	// Адрес строки ввода — стандартная переменная `title`: по ней называется
	// вкладка, и она не меняется от добавленных параметров. Документ,
	// созданный с одним `location`, берёт его как адрес строки ввода.
	if (hasVariable(FetchApiVariables::kTitle)) {
		d->widget->setLocation(variable(FetchApiVariables::kTitle).toString());
	}
	else if (hasVariable(FetchApiVariables::kLocation)) {
		d->widget->setLocation(variable(FetchApiVariables::kLocation).toString());
	}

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
	// `title` — введённый адрес (он же имя вкладки), `location` — собранный
	// адрес запроса с query-параметрами (он же подсказка вкладки).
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

	// Стандартные имена запроса: `title` — введённый адрес, `location` —
	// собранный адрес с query. `url` — второе имя адреса ответа, поэтому оно
	// тоже видно в списке переменных документа с самого начала.
	if (const auto ctx = context()) {
		ctx->setVariableAlias(FetchApiVariables::kUrlLegacy,
			FetchApiVariables::kResponseUrl);
	}

	applyContextToWidget();

	// Состояние запроса записывается сразу: у только что созданного документа
	// в контексте уже есть `title`, `location` и остальные переменные, а не
	// только те, что передал диалог создания.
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

	auto* requestLabel = new ElidedLabel(editor);
	requestLabel->setObjectName(QStringLiteral("FetchRequestLocation"));
	requestLabel->setFullText(QStringLiteral("%1 %2")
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

	form->insertRow(0, tr("Запрос:"), requestLabel);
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
	return { request };
}

void FetchApiDocument::refresh() {
	d->applyServices();
	applyContextToWidget();
}

bool FetchApiDocument::save() {
	// Состояние запроса живёт в контексте и не требует отдельного сохранения.
	return true;
}
