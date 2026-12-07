#include "Content/FetchApiModule/widgets/fetch_api_widget.h"
#include <QNetworkRequest>
#include "Content/FetchApiModule/models/fetch_opt.h"
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/FetchApiModule/services/fetch_service.h"
#include "Content/FetchApiModule/widgets/fetch_header_dialog.h"

#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/extensions/text_edit_extensions.h"
#include "Libs/BaseWidgets/key_value/key_value_editor_widget.h"

#include <QComboBox>
#include <QDialog>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QSplitter>
#include <QStyle>
#include <QTabWidget>
#include <QTextOption>
#include <QVBoxLayout>

namespace {

/// Переприменяет стиль темы после изменения динамического свойства.
void refreshStyle(QWidget* widget) {
	if (!widget) {
		return;
	}

	widget->style()->unpolish(widget);
	widget->style()->polish(widget);
	widget->update();
}

/// Ответ в формате JSON показывается с отступами, остальное — как есть.
QString prettyResponseText(const FetchApiResult& result) {
	const auto text = result.text();
	if (result.mimeType() != QLatin1String("application/json")) {
		return text;
	}

	QJsonParseError error;
	const auto document = QJsonDocument::fromJson(text.toUtf8(), &error);
	if (error.error != QJsonParseError::NoError || document.isNull()) {
		return text;
	}

	return QString::fromUtf8(document.toJson(QJsonDocument::Indented));
}

} // namespace

class FetchApiWidget::Private {
public:
	/// Тип авторизации; значение хранится в данных элемента комбобокса.
	enum AuthType {
		AuthNone = 0,
		AuthBasic,
		AuthBearer,
		AuthApiKey,
	};

	Private(FetchApiWidget* parent) : q(parent) { }
	FetchApiWidget* q;

	FetchApiService* service = nullptr;

	QComboBox* methodCombo = nullptr;
	QLineEdit* urlEdit = nullptr;

	/// Параметры отправки, которыми управляет документ через панель свойств.
	FetchApiHandlerType handlerType = FetchApiHandlerType::Rest;
	FetchApiSslPolicy sslPolicyValue = FetchApiSslPolicy::Strict;
	QString caFileValue;
	/// -1 — умолчание сервиса, 0 — бесконечно.
	int timeoutMsValue = -1;
	int connectionTimeoutMsValue = -1;
	bool verboseValue = false;

	/// Параметры встроенных редакторов: запроса и ответа. Значения приходят
	/// от документа (`documents.text.*`) и меняются в панели «Свойства».
	FetchApiEditorSettings requestEditorSettings;
	FetchApiEditorSettings responseEditorSettings;

	/// Сервис подсветки и справочник заголовков: приходят от документа.
	const LanguageService* languages = nullptr;
	FetchApiHeadersService* headersService = nullptr;

	QPlainTextEdit* bodyEdit = nullptr;
	KeyValueEditorWidget* headersEditor = nullptr;
	KeyValueEditorWidget* paramsEditor = nullptr;
	QComboBox* authTypeCombo = nullptr;
	QLineEdit* authNameEdit = nullptr;
	QLineEdit* authValueEdit = nullptr;
	QLabel* authNameLabel = nullptr;
	QLabel* authValueLabel = nullptr;
	QComboBox* authAddToCombo = nullptr;

	/// Ответ — text-editor: кодировка и язык берутся из ответа.
	QTabWidget* responseTabs = nullptr;
	PagedTextEditor* responseBody = nullptr;
	KeyValueEditorWidget* responseHeaders = nullptr;
	KeyValueEditorWidget* responseCookies = nullptr;
	QLabel* statusLabel = nullptr;
	QLabel* timeLabel = nullptr;
	QLabel* sizeLabel = nullptr;
	QProgressBar* progressBar = nullptr;

	bool busy = false;

	void setupUi();
	void updateAuthControls();
	void setBusy(bool value);
	/// (Пере)создаёт text-editor ответа: нужен при появлении сервиса подсветки.
	void createResponseBody();
	/// Применяет параметры к редакторам запроса (тело и текстовый вид пар).
	void applyRequestEditorSettings();
	/// Применяет параметры к редактору ответа (`PagedTextEditor`).
	void applyResponseEditorSettings();
	/// Задаёт параметры встроенному text-editor'у KeyValueEditorWidget.
	static void applyKeyValueEditorSettings(KeyValueEditorWidget* editor,
		const FetchApiEditorSettings& settings);
	/// Диалог известных заголовков для кнопки «+»; false — ничего не выбрано.
	bool pickHeaders();

	FetchApiMethod currentMethod() const;

	void applyAuth(FetchApiOpt& options) const;
	/// Общие поля запроса без чтения файла CA (его читает requestOptions()).
	FetchApiOpt baseOptions() const;

	void setResponseText(const QString& text, const QString& mimeType);
	void clearResponseText();
	void setResponseHeaders(const QHttpHeaders& headers);
	void setResponseCookies(const QList<QPair<QString, QString>>& cookies);

	static FetchApiKeyValues editorKeyValues(const KeyValueEditorWidget* editor);
	static std::vector<KeyValueEditorWidget::Parameter> toParameters(
		const FetchApiKeyValues& values);
	static QFont monoFont();
	static QString formatBytes(qint64 bytes);
};

FetchApiWidget::FetchApiWidget(FetchApiService* service, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->service = service;
	d->setupUi();

	if (!d->service) {
		d->statusLabel->setProperty("state", QStringLiteral("error"));
		refreshStyle(d->statusLabel);
		d->statusLabel->setText(tr("HTTP-сервис недоступен"));
	}
}

FetchApiWidget::~FetchApiWidget() = default;

void FetchApiWidget::Private::setupUi() {
	auto* mainLayout = new QVBoxLayout(q);
	mainLayout->setContentsMargins(15, 15, 15, 15);
	mainLayout->setSpacing(10);

	// --- Строка запроса: метод и адрес -------------------------------------
	// Отправка и её параметры (тип обработчика, TLS) живут в ленте документа
	// и панели «Свойства».
	auto* topBar = new QHBoxLayout();

	methodCombo = new QComboBox();
	methodCombo->setObjectName(QStringLiteral("FetchMethodCombo"));
	methodCombo->addItem(QStringLiteral("GET"), static_cast<int>(FetchApiMethod::Get));
	methodCombo->addItem(QStringLiteral("POST"), static_cast<int>(FetchApiMethod::Post));
	methodCombo->addItem(QStringLiteral("PUT"), static_cast<int>(FetchApiMethod::Put));
	methodCombo->addItem(QStringLiteral("DELETE"), static_cast<int>(FetchApiMethod::Delete));
	methodCombo->addItem(QStringLiteral("PATCH"), static_cast<int>(FetchApiMethod::Patch));
	methodCombo->addItem(QStringLiteral("HEAD"), static_cast<int>(FetchApiMethod::Head));
	methodCombo->setMinimumWidth(110);

	urlEdit = new QLineEdit();
	urlEdit->setObjectName(QStringLiteral("FetchUrlEdit"));
	urlEdit->setClearButtonEnabled(true);
	urlEdit->setPlaceholderText(QStringLiteral(
		"https://api.example.com/v1/users"));
	// Длинный адрес не должен задавать минимальную ширину: правило системы —
	// контент документа не растягивает и не двигает главное окно.
	urlEdit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

	topBar->addWidget(methodCombo);
	topBar->addWidget(urlEdit, 1);

	// --- Область запроса ----------------------------------------------------
	auto* requestPanel = new QWidget();
	auto* requestLayout = new QVBoxLayout(requestPanel);
	requestLayout->setContentsMargins(0, 0, 0, 0);

	auto* requestTabs = new QTabWidget();
	requestTabs->setObjectName(QStringLiteral("FetchRequestTabs"));

	bodyEdit = new QPlainTextEdit();
	bodyEdit->setObjectName(QStringLiteral("FetchBodyEdit"));
	bodyEdit->setPlaceholderText(QStringLiteral("{\n  \"key\": \"value\"\n}"));
	bodyEdit->setFont(monoFont());
	Extensions::TextEdit::setTabDistance(bodyEdit, 2);

	headersEditor = new KeyValueEditorWidget();
	headersEditor->setObjectName(QStringLiteral("FetchRequestHeaders"));
	// «+» в заголовках открывает диалог известных заголовков из базы fetch_api.
	headersEditor->setAddHandler([this]() { return pickHeaders(); });

	paramsEditor = new KeyValueEditorWidget();
	paramsEditor->setObjectName(QStringLiteral("FetchRequestParams"));

	auto* authPanel = new QWidget();
	authPanel->setObjectName(QStringLiteral("FetchRequestAuth"));
	auto* authForm = new QFormLayout(authPanel);

	authTypeCombo = new QComboBox();
	authTypeCombo->setObjectName(QStringLiteral("FetchAuthTypeCombo"));
	authTypeCombo->addItem(QStringLiteral("Без авторизации"), Private::AuthNone);
	authTypeCombo->addItem(QStringLiteral("Basic"), Private::AuthBasic);
	authTypeCombo->addItem(QStringLiteral("Bearer token"), Private::AuthBearer);
	authTypeCombo->addItem(QStringLiteral("API key"), Private::AuthApiKey);

	authNameEdit = new QLineEdit();
	authNameEdit->setObjectName(QStringLiteral("FetchAuthNameEdit"));

	authValueEdit = new QLineEdit();
	authValueEdit->setObjectName(QStringLiteral("FetchAuthValueEdit"));

	authNameLabel = new QLabel(QStringLiteral("Логин:"));
	authValueLabel = new QLabel(QStringLiteral("Пароль:"));

	authAddToCombo = new QComboBox();
	authAddToCombo->setObjectName(QStringLiteral("FetchAuthAddToCombo"));
	authAddToCombo->addItem(QStringLiteral("Заголовок"), 0);
	authAddToCombo->addItem(QStringLiteral("Query-параметр"), 1);

	authForm->addRow(QStringLiteral("Тип:"), authTypeCombo);
	authForm->addRow(authNameLabel, authNameEdit);
	authForm->addRow(authValueLabel, authValueEdit);
	authForm->addRow(QStringLiteral("Передавать как:"), authAddToCombo);

	requestTabs->addTab(bodyEdit, QStringLiteral("Body"));
	requestTabs->addTab(headersEditor, QStringLiteral("Headers"));
	requestTabs->addTab(paramsEditor, QStringLiteral("Params"));
	requestTabs->addTab(authPanel, QStringLiteral("Auth"));

	requestLayout->addWidget(requestTabs);

	// --- Область ответа -----------------------------------------------------
	auto* responsePanel = new QWidget();
	auto* responseLayout = new QVBoxLayout(responsePanel);
	responseLayout->setContentsMargins(0, 0, 0, 0);

	auto* statusBar = new QHBoxLayout();

	statusLabel = new QLabel();
	statusLabel->setObjectName(QStringLiteral("FetchStatus"));
	statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

	timeLabel = new QLabel(QStringLiteral("Time: —"));
	timeLabel->setObjectName(QStringLiteral("FetchTime"));

	sizeLabel = new QLabel(QStringLiteral("Size: —"));
	sizeLabel->setObjectName(QStringLiteral("FetchSize"));

	progressBar = new QProgressBar();
	progressBar->setObjectName(QStringLiteral("FetchProgress"));
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	progressBar->setMaximumWidth(120);
	progressBar->setMaximumHeight(16);
	progressBar->setTextVisible(false);

	statusBar->addWidget(statusLabel, 1);
	statusBar->addWidget(timeLabel);
	statusBar->addWidget(sizeLabel);
	statusBar->addWidget(progressBar);

	responseTabs = new QTabWidget();
	responseTabs->setObjectName(QStringLiteral("FetchResponseTabs"));

	// Ответ — text-editor: язык подсветки берётся из Content-Type ответа,
	// а текст декодируется по charset (это делает FetchApiResult::text()).
	createResponseBody();

	responseHeaders = new KeyValueEditorWidget();
	responseHeaders->setObjectName(QStringLiteral("FetchResponseHeaders"));
	responseHeaders->setReadonly(true);

	responseCookies = new KeyValueEditorWidget();
	responseCookies->setObjectName(QStringLiteral("FetchResponseCookies"));
	responseCookies->setReadonly(true);

	responseTabs->addTab(responseHeaders, QStringLiteral("Headers"));
	responseTabs->addTab(responseCookies, QStringLiteral("Cookies"));

	responseLayout->addLayout(statusBar);
	responseLayout->addWidget(responseTabs);

	auto* splitter = new QSplitter(Qt::Vertical);
	splitter->addWidget(requestPanel);
	splitter->addWidget(responsePanel);
	splitter->setStretchFactor(0, 1);
	splitter->setStretchFactor(1, 1);

	mainLayout->addLayout(topBar);
	mainLayout->addWidget(splitter, 1);

	// --- Связи --------------------------------------------------------------
	QObject::connect(urlEdit, &QLineEdit::returnPressed, q, &FetchApiWidget::sendRequest);
	QObject::connect(authTypeCombo, &QComboBox::currentIndexChanged, q,
		[this](int) { updateAuthControls(); });

	// Любая правка полей запроса: документ держит переменные контекста
	// в актуальном состоянии (UI → контекст).
	const auto notifyEdited = [this]() {
		emit q->requestEdited();
	};
	QObject::connect(urlEdit, &QLineEdit::textChanged, q,
		[notifyEdited](const QString&) { notifyEdited(); });
	QObject::connect(methodCombo, &QComboBox::currentIndexChanged, q,
		[notifyEdited](int) { notifyEdited(); });
	QObject::connect(bodyEdit, &QPlainTextEdit::textChanged, q,
		[notifyEdited]() { notifyEdited(); });
	QObject::connect(paramsEditor, &KeyValueEditorWidget::changed, q,
		[notifyEdited]() { notifyEdited(); });
	QObject::connect(headersEditor, &KeyValueEditorWidget::changed, q,
		[notifyEdited]() { notifyEdited(); });
	QObject::connect(authTypeCombo, &QComboBox::currentIndexChanged, q,
		[notifyEdited](int) { notifyEdited(); });
	QObject::connect(authNameEdit, &QLineEdit::textChanged, q,
		[notifyEdited](const QString&) { notifyEdited(); });
	QObject::connect(authValueEdit, &QLineEdit::textChanged, q,
		[notifyEdited](const QString&) { notifyEdited(); });
	QObject::connect(authAddToCombo, &QComboBox::currentIndexChanged, q,
		[notifyEdited](int) { notifyEdited(); });

	updateAuthControls();

	// Начальные параметры редакторов — те, с которыми они созданы. Документ
	// при привязке контекста заменит их значениями `documents.text.*`.
	requestEditorSettings.wordWrap = bodyEdit->wordWrapMode() != QTextOption::NoWrap;
	requestEditorSettings.fontSize = bodyEdit->font().pointSize() > 0
		? bodyEdit->font().pointSize() : 11;
	requestEditorSettings.tabWidth = 2;
	responseEditorSettings.wordWrap = responseBody->wordWrap();
	responseEditorSettings.fontSize = responseBody->fontSize();
	responseEditorSettings.tabWidth = responseBody->tabWidth();
	responseEditorSettings.lineNumbers = responseBody->lineNumbersVisible();
}

void FetchApiWidget::Private::createResponseBody() {
	QString text;
	if (responseBody) {
		text = responseBody->text();
	}

	auto* editor = new PagedTextEditor();
	editor->setObjectName(QStringLiteral("FetchResponseBody"));
	editor->setLanguageService(languages);
	editor->setReadOnly(true);
	editor->setWordWrap(false);
	editor->setLineNumbersVisible(false);
	editor->setPlaceholderText(FetchApiWidget::tr("Ответ сервера появится здесь..."));
	editor->setText(text);

	if (responseBody) {
		const int index = responseTabs->indexOf(responseBody);
		responseTabs->removeTab(index);
		responseBody->deleteLater();
		responseTabs->insertTab(index, editor, QStringLiteral("Body"));
		responseTabs->setCurrentIndex(index);
	}
	else {
		responseTabs->insertTab(0, editor, QStringLiteral("Body"));
	}

	responseBody = editor;
}

void FetchApiWidget::Private::applyKeyValueEditorSettings(KeyValueEditorWidget* editor,
	const FetchApiEditorSettings& settings) {
	if (!editor) {
		return;
	}

	// KeyValueEditorWidget создаёт встроенный PagedTextEditor сам и
	// пересоздаёт его при смене сервиса подсветки, поэтому редактор ищем по
	// объектному имени при каждом применении параметров.
	auto* textEditor = editor->findChild<PagedTextEditor*>(
		QStringLiteral("KeyValueTextEditor"));
	if (!textEditor) {
		return;
	}

	textEditor->setWordWrap(settings.wordWrap);
	if (settings.fontSize > 0) {
		textEditor->setFontSize(settings.fontSize);
	}
	textEditor->setTabWidth(settings.tabWidth);
}

void FetchApiWidget::Private::applyRequestEditorSettings() {
	// Тело запроса — QPlainTextEdit: перенос, шрифт и ширина табуляции
	// задаются его собственными средствами.
	if (bodyEdit) {
		bodyEdit->setWordWrapMode(requestEditorSettings.wordWrap
			? QTextOption::WrapAtWordBoundaryOrAnywhere
			: QTextOption::NoWrap);
		if (requestEditorSettings.fontSize > 0) {
			QFont font = bodyEdit->font();
			font.setPointSize(requestEditorSettings.fontSize);
			bodyEdit->setFont(font);
		}
		Extensions::TextEdit::setTabDistance(bodyEdit,
			requestEditorSettings.tabWidth);
	}

	// Текстовый вид заголовков и параметров — тот же text-editor.
	applyKeyValueEditorSettings(headersEditor, requestEditorSettings);
	applyKeyValueEditorSettings(paramsEditor, requestEditorSettings);
}

void FetchApiWidget::Private::applyResponseEditorSettings() {
	if (!responseBody) {
		return;
	}

	responseBody->setWordWrap(responseEditorSettings.wordWrap);
	if (responseEditorSettings.fontSize > 0) {
		responseBody->setFontSize(responseEditorSettings.fontSize);
	}
	responseBody->setTabWidth(responseEditorSettings.tabWidth);
	responseBody->setLineNumbersVisible(responseEditorSettings.lineNumbers);
}

bool FetchApiWidget::Private::pickHeaders() {
	FetchHeaderDialog dialog(headersService, q);
	if (dialog.exec() != QDialog::Accepted) {
		return false;
	}

	const auto selected = dialog.selectedHeaders();
	if (selected.isEmpty()) {
		return false;
	}

	std::vector<KeyValueEditorWidget::Parameter> rows;
	rows.reserve(static_cast<size_t>(selected.size()));
	for (const auto& header : selected) {
		KeyValueEditorWidget::Parameter parameter;
		parameter.name = header.name;
		parameter.value = header.value;
		parameter.description = header.description;
		parameter.isEnabled = true;
		rows.push_back(parameter);
	}

	headersEditor->applyParameters(rows);
	return true;
}

void FetchApiWidget::Private::updateAuthControls() {
	const int type = authTypeCombo->currentData().toInt();

	const bool showName = type != AuthNone;
	const bool showValue = type == AuthBasic || type == AuthApiKey;

	authNameLabel->setVisible(showName);
	authNameEdit->setVisible(showName);
	authValueLabel->setVisible(showValue);
	authValueEdit->setVisible(showValue);
	authAddToCombo->setVisible(type == AuthApiKey);

	switch (type) {
	case AuthBasic:
		authNameLabel->setText(QStringLiteral("Логин:"));
		authValueLabel->setText(QStringLiteral("Пароль:"));
		authNameEdit->setPlaceholderText(QStringLiteral("user"));
		authValueEdit->setPlaceholderText(QStringLiteral("password"));
		authValueEdit->setEchoMode(QLineEdit::Password);
		break;
	case AuthBearer:
		authNameLabel->setText(QStringLiteral("Токен:"));
		authNameEdit->setPlaceholderText(QStringLiteral("токен доступа"));
		authValueEdit->setEchoMode(QLineEdit::Normal);
		break;
	case AuthApiKey:
		authNameLabel->setText(QStringLiteral("Ключ:"));
		authValueLabel->setText(QStringLiteral("Значение:"));
		authNameEdit->setPlaceholderText(QStringLiteral("X-API-Key"));
		authValueEdit->setPlaceholderText(QStringLiteral("значение ключа"));
		authValueEdit->setEchoMode(QLineEdit::Normal);
		break;
	default:
		authValueEdit->setEchoMode(QLineEdit::Normal);
		break;
	}
}

void FetchApiWidget::Private::setBusy(bool value) {
	busy = value;
	methodCombo->setEnabled(!value);
	urlEdit->setReadOnly(value);

	if (value) {
		progressBar->setRange(0, 0);
	}
	else {
		progressBar->setRange(0, 100);
	}
}

FetchApiMethod FetchApiWidget::Private::currentMethod() const {
	const auto value = methodCombo->currentData().toInt();
	return static_cast<FetchApiMethod>(value);
}

void FetchApiWidget::Private::applyAuth(FetchApiOpt& options) const {
	const int type = authTypeCombo->currentData().toInt();
	const auto name = authNameEdit->text().trimmed();
	const auto value = authValueEdit->text();

	switch (type) {
	case AuthBasic: {
		if (name.isEmpty()) {
			return;
		}

		const auto raw = QStringLiteral("%1:%2").arg(name, value).toUtf8();
		options.addHeader(QStringLiteral("Authorization"),
			QStringLiteral("Basic %1").arg(QString::fromLatin1(raw.toBase64())));
		break;
	}
	case AuthBearer: {
		if (name.isEmpty()) {
			return;
		}

		options.addHeader(QStringLiteral("Authorization"),
			QStringLiteral("Bearer %1").arg(name));
		break;
	}
	case AuthApiKey: {
		const auto key = name.isEmpty() ? QStringLiteral("X-API-Key") : name;
		if (authAddToCombo->currentData().toInt() == 1) {
			options.addParameter(key, value);
		}
		else {
			options.addHeader(key, value);
		}
		break;
	}
	default:
		break;
	}
}

void FetchApiWidget::Private::setResponseText(const QString& text, const QString& mimeType) {
	if (!responseBody) {
		return;
	}

	responseBody->setText(text);

	// Язык подсветки — из mime-типа ответа. Неизвестный тип (или сервис
	// подсветки не подключён) — обычный текст.
	const auto mime = mimeType.trimmed().isEmpty()
		? QStringLiteral("text/plain") : mimeType.trimmed();
	if (!responseBody->setContentType(mime)) {
		responseBody->setHighlightingEnabled(false);
	}
}

void FetchApiWidget::Private::clearResponseText() {
	if (responseBody) {
		responseBody->setText(QString());
	}
}

void FetchApiWidget::Private::setResponseHeaders(const QHttpHeaders& headers) {
	std::vector<KeyValueEditorWidget::Parameter> parameters;
	parameters.reserve(static_cast<size_t>(headers.size()));
	for (qsizetype i = 0; i < headers.size(); i++) {
		KeyValueEditorWidget::Parameter parameter;
		parameter.name = FetchApiFormat::headerName(QString::fromLatin1(headers.nameAt(i)));
		parameter.value = QString::fromUtf8(headers.valueAt(i));
		parameter.description.clear();
		parameter.isEnabled = true;
		parameters.push_back(parameter);
	}

	responseHeaders->setParameters(parameters);
}

void FetchApiWidget::Private::setResponseCookies(const QList<QPair<QString, QString>>& cookies) {
	std::vector<KeyValueEditorWidget::Parameter> parameters;
	parameters.reserve(static_cast<size_t>(cookies.size()));
	for (const auto& [name, attributes] : cookies) {
		KeyValueEditorWidget::Parameter parameter;
		parameter.name = name;
		parameter.value = attributes;
		parameter.description.clear();
		parameter.isEnabled = true;
		parameters.push_back(parameter);
	}

	responseCookies->setParameters(parameters);
}

FetchApiKeyValues FetchApiWidget::Private::editorKeyValues(const KeyValueEditorWidget* editor) {
	FetchApiKeyValues values;
	if (!editor) {
		return values;
	}

	for (const auto& parameter : editor->parameters()) {
		if (!parameter.isEnabled) {
			continue;
		}

		const auto name = parameter.name.trimmed();
		if (name.isEmpty()) {
			continue;
		}

		values[name] = parameter.value;
	}

	return values;
}

std::vector<KeyValueEditorWidget::Parameter> FetchApiWidget::Private::toParameters(
	const FetchApiKeyValues& values) {
	std::vector<KeyValueEditorWidget::Parameter> parameters;
	parameters.reserve(values.size());
	for (const auto& [name, value] : values) {
		KeyValueEditorWidget::Parameter parameter;
		parameter.name = name;
		parameter.value = value;
		parameter.isEnabled = true;
		parameters.push_back(parameter);
	}

	return parameters;
}

QFont FetchApiWidget::Private::monoFont() {
	QFont font(QStringLiteral("Consolas"), 11);
	if (!font.exactMatch()) {
		font = QFont(QStringLiteral("Courier New"), 11);
	}

	return font;
}

QString FetchApiWidget::Private::formatBytes(qint64 bytes) {
	if (bytes < 1024) {
		return QStringLiteral("%1 B").arg(bytes);
	}
	if (bytes < 1024 * 1024) {
		return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
	}
	return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
}

FetchApiOpt FetchApiWidget::Private::baseOptions() const {
	FetchApiOpt options(q->location(),
		editorKeyValues(paramsEditor),
		editorKeyValues(headersEditor));
	options.setMethod(currentMethod());
	options.setBodyText(q->bodyText());
	options.setSslPolicy(sslPolicyValue);
	options.setHandler(handlerType);
	options.setTimeoutMs(timeoutMsValue);
	options.setConnectionTimeoutMs(connectionTimeoutMsValue);
	options.setVerbose(verboseValue);
	applyAuth(options);
	return options;
}

FetchApiOpt FetchApiWidget::requestOptions() const {
	auto options = d->baseOptions();

	if (options.sslPolicy() == FetchApiSslPolicy::TrustCustomCa) {
		const auto path = caFile();
		if (!path.isEmpty()) {
			QString error;
			if (!options.loadCustomCaFromFile(path, &error)) {
				qWarning() << "FetchApiWidget:" << error;
			}
		}
	}

	return options;
}

QString FetchApiWidget::requestJson() const {
	return d->baseOptions().requestJson();
}

QString FetchApiWidget::location() const {
	return d->urlEdit->text().trimmed();
}

QString FetchApiWidget::requestUrl() const {
	return d->baseOptions().request().url().toString();
}

void FetchApiWidget::setLocation(const QString& location) {
	d->urlEdit->setText(location);
}

FetchApiMethod FetchApiWidget::method() const {
	return d->currentMethod();
}

void FetchApiWidget::setMethod(FetchApiMethod method) {
	const auto index = d->methodCombo->findData(static_cast<int>(method));
	if (index >= 0) {
		d->methodCombo->setCurrentIndex(index);
	}
}

QString FetchApiWidget::bodyText() const {
	return d->bodyEdit->toPlainText();
}

void FetchApiWidget::setBodyText(const QString& text) {
	if (d->bodyEdit->toPlainText() == text) {
		return;
	}

	d->bodyEdit->setPlainText(text);
}

QString FetchApiWidget::parametersFormatted() const {
	return FetchApiFormat::formatKeyValues(Private::editorKeyValues(d->paramsEditor));
}

void FetchApiWidget::setParametersFormatted(const QString& parameters) {
	d->paramsEditor->setParameters(Private::toParameters(
		FetchApiFormat::parseKeyValues(parameters)));
}

QString FetchApiWidget::headersFormatted() const {
	return FetchApiFormat::formatKeyValues(Private::editorKeyValues(d->headersEditor));
}

void FetchApiWidget::setHeadersFormatted(const QString& headers) {
	d->headersEditor->setParameters(Private::toParameters(
		FetchApiFormat::parseKeyValues(headers)));
}

FetchApiSslPolicy FetchApiWidget::sslPolicy() const {
	return d->sslPolicyValue;
}

void FetchApiWidget::setSslPolicy(FetchApiSslPolicy policy) {
	d->sslPolicyValue = policy;
}

QString FetchApiWidget::caFile() const {
	return d->caFileValue;
}

void FetchApiWidget::setCaFile(const QString& path) {
	d->caFileValue = path;
}

FetchApiHandlerType FetchApiWidget::handler() const {
	return d->handlerType;
}

void FetchApiWidget::setHandler(FetchApiHandlerType handler) {
	d->handlerType = handler;
}

int FetchApiWidget::timeoutMs() const {
	return d->timeoutMsValue;
}

void FetchApiWidget::setTimeoutMs(int value) {
	d->timeoutMsValue = value;
}

int FetchApiWidget::connectionTimeoutMs() const {
	return d->connectionTimeoutMsValue;
}

void FetchApiWidget::setConnectionTimeoutMs(int value) {
	d->connectionTimeoutMsValue = value;
}

bool FetchApiWidget::verbose() const {
	return d->verboseValue;
}

void FetchApiWidget::setVerbose(bool value) {
	d->verboseValue = value;
}

FetchApiEditorSettings FetchApiWidget::requestEditorSettings() const {
	return d->requestEditorSettings;
}

void FetchApiWidget::setRequestEditorSettings(const FetchApiEditorSettings& settings) {
	d->requestEditorSettings = settings;
	if (d->requestEditorSettings.fontSize <= 0 && d->bodyEdit) {
		d->requestEditorSettings.fontSize = d->bodyEdit->font().pointSize() > 0
			? d->bodyEdit->font().pointSize() : 11;
	}
	d->requestEditorSettings.tabWidth =
		qMax(1, d->requestEditorSettings.tabWidth);
	d->applyRequestEditorSettings();
}

FetchApiEditorSettings FetchApiWidget::responseEditorSettings() const {
	return d->responseEditorSettings;
}

void FetchApiWidget::setResponseEditorSettings(const FetchApiEditorSettings& settings) {
	d->responseEditorSettings = settings;
	if (d->responseEditorSettings.fontSize <= 0 && d->responseBody) {
		d->responseEditorSettings.fontSize = d->responseBody->fontSize();
	}
	d->responseEditorSettings.tabWidth =
		qMax(1, d->responseEditorSettings.tabWidth);
	d->applyResponseEditorSettings();
}

void FetchApiWidget::setLanguageService(const LanguageService* service) {
	if (d->languages == service) {
		return;
	}

	d->languages = service;
	d->createResponseBody();
	d->applyResponseEditorSettings();
	if (d->headersEditor) {
		d->headersEditor->setLanguageService(service);
	}
	if (d->paramsEditor) {
		d->paramsEditor->setLanguageService(service);
	}
	// KeyValueEditorWidget пересоздаёт встроенный text-editor при смене
	// сервиса: параметры редакторов запроса применяются заново.
	d->applyRequestEditorSettings();
}

const LanguageService* FetchApiWidget::languageService() const {
	return d->languages;
}

void FetchApiWidget::setHeadersService(FetchApiHeadersService* service) {
	d->headersService = service;
}

bool FetchApiWidget::isBusy() const {
	return d->busy;
}

void FetchApiWidget::sendRequest() {
	if (d->busy) {
		return;
	}

	if (!d->service) {
		showError(tr("HTTP-сервис недоступен"));
		emit requestFailed(tr("HTTP-сервис недоступен"));
		return;
	}

	auto options = requestOptions();
	if (!options.isValid()) {
		const auto message = location().isEmpty()
			? tr("Не задан адрес запроса")
			: tr("Некорректный адрес запроса: %1").arg(location());
		showError(message);
		emit requestFailed(message);
		return;
	}

	clearResult();
	d->setBusy(true);
	d->statusLabel->setProperty("state", QString());
	refreshStyle(d->statusLabel);
	d->statusLabel->setText(tr("Отправка: %1").arg(options.describe()));
	emit requestStarted();

	QPointer<FetchApiWidget> self(this);
	const bool started = d->service->execute(options,
		[self](const FetchApiResult& result) {
			if (!self) {
				return;
			}

			self->d->setBusy(false);
			self->showResult(result);
			emit self->requestFinished(result);
			if (result.failed) {
				emit self->requestFailed(result.errorMessage());
			}
		},
		[self](qint64 received, qint64 total) {
			if (!self) {
				return;
			}

			self->showProgress(received, total);
		});

	if (!started) {
		const auto message = d->service->lastError();
		showError(message);
		emit requestFailed(message);
	}
}

void FetchApiWidget::showResult(const FetchApiResult& result) {
	d->setBusy(false);

	d->statusLabel->setProperty("state",
		result.failed ? QStringLiteral("error") : QStringLiteral("success"));
	refreshStyle(d->statusLabel);

	const auto status = result.statusCode > 0
		? QStringLiteral("%1 %2").arg(result.statusCode).arg(result.statusText).trimmed()
		: tr("Ошибка");
	d->statusLabel->setText(status);
	d->statusLabel->setToolTip(result.failed
		? result.errorMessage()
		: result.url.toString());

	d->timeLabel->setText(tr("Time: %1 ms").arg(result.elapsedMs));
	d->sizeLabel->setText(tr("Size: %1").arg(Private::formatBytes(result.size)));

	auto text = prettyResponseText(result);
	if (result.failed && text.isEmpty()) {
		text = result.errorMessage();
	}
	d->setResponseText(text, result.mimeType());
	d->setResponseHeaders(result.headers);
	d->setResponseCookies(result.cookies());

	d->progressBar->setRange(0, 100);
	d->progressBar->setValue(100);
	d->progressBar->setProperty("state",
		result.failed ? QStringLiteral("error") : QString());
	refreshStyle(d->progressBar);
}

void FetchApiWidget::showError(const QString& message) {
	d->setBusy(false);

	d->statusLabel->setProperty("state", QStringLiteral("error"));
	refreshStyle(d->statusLabel);
	d->statusLabel->setText(tr("Ошибка"));
	d->statusLabel->setToolTip(message);

	d->timeLabel->setText(QStringLiteral("Time: —"));
	d->sizeLabel->setText(QStringLiteral("Size: —"));

	d->setResponseText(message, QString());
	d->setResponseHeaders(QHttpHeaders());
	d->setResponseCookies({});

	d->progressBar->setRange(0, 100);
	d->progressBar->setValue(100);
	d->progressBar->setProperty("state", QStringLiteral("error"));
	refreshStyle(d->progressBar);
}

void FetchApiWidget::showProgress(qint64 received, qint64 total) {
	if (total > 0) {
		d->progressBar->setRange(0, static_cast<int>(total));
		d->progressBar->setValue(static_cast<int>(received));
		d->sizeLabel->setText(tr("Size: %1 / %2")
			.arg(Private::formatBytes(received), Private::formatBytes(total)));
		return;
	}

	// Размер неизвестен: бегущая полоска (0..0) и растущий счётчик.
	d->progressBar->setRange(0, 0);
	d->sizeLabel->setText(tr("Size: %1").arg(Private::formatBytes(received)));
}

void FetchApiWidget::clearResult() {
	d->clearResponseText();
	d->setResponseHeaders(QHttpHeaders());
	d->setResponseCookies({});

	d->statusLabel->setText(QString());
	d->statusLabel->setToolTip(QString());
	d->statusLabel->setProperty("state", QString());
	refreshStyle(d->statusLabel);

	d->timeLabel->setText(QStringLiteral("Time: —"));
	d->sizeLabel->setText(QStringLiteral("Size: —"));

	d->progressBar->setRange(0, 100);
	d->progressBar->setValue(0);
	d->progressBar->setProperty("state", QString());
	refreshStyle(d->progressBar);
}
