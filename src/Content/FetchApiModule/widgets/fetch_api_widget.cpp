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

#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QFont>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTabWidget>
#include <QTextOption>
#include <QToolButton>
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

void applyFontFamily(PagedTextEditor* editor, const QString& family) {
	if (!editor || family.isEmpty()) {
		return;
	}

	QFont font = editor->font();
	font.setFamily(family);
	editor->setFont(font);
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

	/// Режим тела и его редакторы. Данные режимов не стираются при
	/// переключении: у каждого своя переменная контекста.
	QComboBox* bodyModeCombo = nullptr;
	QStackedWidget* bodyStack = nullptr;
	PagedTextEditor* bodyEdit = nullptr;
	KeyValueEditorWidget* formBodyEditor = nullptr;
	KeyValueEditorWidget* multipartBodyEditor = nullptr;
	QLabel* bodyNoneLabel = nullptr;
	QWidget* requestBodyPage = nullptr;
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
	QWidget* responseBodyPage = nullptr;
	QHBoxLayout* responseBodyLayout = nullptr;
	PagedTextEditor* responseBody = nullptr;
	KeyValueEditorWidget* responseHeaders = nullptr;
	KeyValueEditorWidget* responseCookies = nullptr;
	QLabel* statusLabel = nullptr;
	QLabel* timeLabel = nullptr;
	QLabel* sizeLabel = nullptr;
	QProgressBar* progressBar = nullptr;
	QToolButton* cancelButton = nullptr;
	QString currentRequestId;
	/// Mime-тип последнего ответа: по нему «Авто»-язык восстанавливается,
	/// если пользователь снял ручной выбор языка.
	QString lastResponseMime;

	bool busy = false;

	void setupUi();
	void updateAuthControls();
	void updateBodyModeUi();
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

	// Режим тела: none / JSON / x-www-form-urlencoded / multipart/form-data.
	// У каждого режима свой редактор и своя переменная контекста, поэтому
	// переключение не стирает уже введённые данные.
	bodyModeCombo = new QComboBox();
	bodyModeCombo->setObjectName(QStringLiteral("FetchBodyModeCombo"));
	bodyModeCombo->addItem(QStringLiteral("Без тела"),
		static_cast<int>(FetchApiBodyMode::None));
	bodyModeCombo->addItem(QStringLiteral("JSON"),
		static_cast<int>(FetchApiBodyMode::Json));
	bodyModeCombo->addItem(QStringLiteral("x-www-form-urlencoded"),
		static_cast<int>(FetchApiBodyMode::UrlEncoded));
	bodyModeCombo->addItem(QStringLiteral("multipart/form-data"),
		static_cast<int>(FetchApiBodyMode::Multipart));

	bodyStack = new QStackedWidget();
	bodyStack->setObjectName(QStringLiteral("FetchBodyStack"));

	bodyEdit = new PagedTextEditor();
	bodyEdit->setObjectName(QStringLiteral("FetchBodyEdit"));
	bodyEdit->setPlaceholderText(QStringLiteral("{\n  \"key\": \"value\"\n}"));
	bodyEdit->setLineNumbersVisible(false);
	bodyEdit->setWordWrap(false);

	formBodyEditor = new KeyValueEditorWidget();
	formBodyEditor->setObjectName(QStringLiteral("FetchBodyForm"));

	multipartBodyEditor = new KeyValueEditorWidget();
	multipartBodyEditor->setObjectName(QStringLiteral("FetchBodyMultipart"));

	bodyNoneLabel = new QLabel(tr("Тело запроса не отправляется."));
	bodyNoneLabel->setObjectName(QStringLiteral("FetchBodyNone"));
	bodyNoneLabel->setAlignment(Qt::AlignCenter);
	bodyNoneLabel->setWordWrap(true);

	bodyStack->addWidget(bodyNoneLabel);
	bodyStack->addWidget(bodyEdit);
	bodyStack->addWidget(formBodyEditor);
	bodyStack->addWidget(multipartBodyEditor);

	// Кнопки справа от тела запроса: глифы и подсказки, без подписей.
	auto* requestButtons = new QVBoxLayout();
	requestButtons->setContentsMargins(0, 0, 0, 0);
	requestButtons->setSpacing(4);
	auto addBodyButton = [requestButtons](QWidget* parent, const QString& glyph,
		const QString& tooltip, const QString& objectName) {
		auto* button = new QToolButton(parent);
		button->setObjectName(objectName);
		button->setText(glyph);
		button->setToolTip(tooltip);
		button->setToolButtonStyle(Qt::ToolButtonTextOnly);
		button->setAutoRaise(true);
		requestButtons->addWidget(button);
		return button;
	};

	requestBodyPage = new QWidget(requestPanel);
	auto* requestBodyLayout = new QHBoxLayout(requestBodyPage);
	requestBodyLayout->setContentsMargins(0, 0, 0, 0);
	requestBodyLayout->setSpacing(4);

	auto* requestBodyColumn = new QVBoxLayout();
	requestBodyColumn->setContentsMargins(0, 0, 0, 0);
	requestBodyColumn->setSpacing(4);
	requestBodyColumn->addWidget(bodyModeCombo);
	requestBodyColumn->addWidget(bodyStack, 1);
	requestBodyLayout->addLayout(requestBodyColumn, 1);

	auto* copyRequestBodyButton = addBodyButton(requestBodyPage,
		QStringLiteral("📄"), tr("Копировать тело запроса в документ"),
		QStringLiteral("FetchCopyRequestBodyToDocument"));
	auto* copyRequestClipboardButton = addBodyButton(requestBodyPage,
		QStringLiteral("⧉"), tr("Копировать тело запроса в буфер обмена"),
		QStringLiteral("FetchCopyRequestBodyToClipboard"));

	// Остальные кнопки — сверху, редактирование запроса — внизу полоски.
	requestButtons->addStretch(1);
	auto* editRequestButton = addBodyButton(requestBodyPage, QStringLiteral("✎"),
		tr("Редактировать запрос во внешнем редакторе"),
		QStringLiteral("FetchEditRequestBody"));

	QObject::connect(editRequestButton, &QToolButton::clicked, q, [this]() {
		emit q->editRequestBodyRequested();
	});
	QObject::connect(copyRequestBodyButton, &QToolButton::clicked, q, [this]() {
		emit q->copyBodyToDocumentRequested(false);
	});
	QObject::connect(copyRequestClipboardButton, &QToolButton::clicked, q, [this]() {
		if (auto* clipboard = QGuiApplication::clipboard()) {
			clipboard->setText(q->currentBodyText());
		}
	});

	auto* requestButtonsContainer = new QWidget(requestBodyPage);
	requestButtonsContainer->setLayout(requestButtons);
	requestBodyLayout->addWidget(requestButtonsContainer, 0);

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

	requestTabs->addTab(requestBodyPage, QStringLiteral("Body"));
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

	cancelButton = new QToolButton();
	cancelButton->setObjectName(QStringLiteral("FetchCancelButton"));
	cancelButton->setText(QStringLiteral("✕"));
	cancelButton->setToolTip(tr("Отменить запрос"));
	cancelButton->setAutoRaise(true);
	cancelButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	cancelButton->setFixedSize(24, 20);
	cancelButton->setVisible(false);
	QObject::connect(cancelButton, &QToolButton::clicked, q, [this] {
		q->cancelRequest();
	});

	statusBar->addWidget(statusLabel, 1);
	statusBar->addWidget(timeLabel);
	statusBar->addWidget(sizeLabel);
	statusBar->addWidget(progressBar);
	statusBar->addWidget(cancelButton);

	responseTabs = new QTabWidget();
	responseTabs->setObjectName(QStringLiteral("FetchResponseTabs"));

	// Ответ — text-editor: язык подсветки берётся из Content-Type ответа,
	// а текст декодируется по charset (это делает FetchApiResult::text()).
	responseBodyPage = new QWidget();
	responseBodyLayout = new QHBoxLayout(responseBodyPage);
	responseBodyLayout->setContentsMargins(0, 0, 0, 0);
	responseBodyLayout->setSpacing(4);
	createResponseBody();

	auto* responseButtons = new QVBoxLayout();
	responseButtons->setContentsMargins(0, 0, 0, 0);
	responseButtons->setSpacing(4);
	auto* copyResponseButton = new QToolButton(responseBodyPage);
	copyResponseButton->setObjectName(QStringLiteral("FetchCopyResponseToDocument"));
	copyResponseButton->setText(QStringLiteral("📄"));
	copyResponseButton->setToolTip(tr("Копировать ответ в документ"));
	copyResponseButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	copyResponseButton->setAutoRaise(true);
	auto* copyResponseClipboardButton = new QToolButton(responseBodyPage);
	copyResponseClipboardButton->setObjectName(QStringLiteral("FetchCopyResponseToClipboard"));
	copyResponseClipboardButton->setText(QStringLiteral("⧉"));
	copyResponseClipboardButton->setToolTip(tr("Копировать ответ в буфер обмена"));
	copyResponseClipboardButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	copyResponseClipboardButton->setAutoRaise(true);
	responseButtons->addWidget(copyResponseButton);
	responseButtons->addWidget(copyResponseClipboardButton);
	responseButtons->addStretch(1);
	responseBodyLayout->addLayout(responseButtons);

	QObject::connect(copyResponseButton, &QToolButton::clicked, q, [this]() {
		emit q->copyBodyToDocumentRequested(true);
	});
	QObject::connect(copyResponseClipboardButton, &QToolButton::clicked, q, [this]() {
		if (auto* clipboard = QGuiApplication::clipboard()) {
			clipboard->setText(q->responseBodyText());
		}
	});

	responseTabs->insertTab(0, responseBodyPage, QStringLiteral("Body"));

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
	QObject::connect(bodyEdit, &PagedTextEditor::contentChanged, q,
		[notifyEdited]() { notifyEdited(); });
	QObject::connect(formBodyEditor, &KeyValueEditorWidget::changed, q,
		[notifyEdited]() { notifyEdited(); });
	QObject::connect(multipartBodyEditor, &KeyValueEditorWidget::changed, q,
		[notifyEdited]() { notifyEdited(); });
	QObject::connect(bodyModeCombo, &QComboBox::currentIndexChanged, q,
		[this, notifyEdited](int) {
			updateBodyModeUi();
			notifyEdited();
		});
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

	// Начальные параметры обоих редакторов одинаковы по набору. Документ
	// при привязке контекста заменит значениями `documents.text.*`.
	requestEditorSettings.wordWrap = bodyEdit->wordWrap();
	requestEditorSettings.fontSize = bodyEdit->fontSize();
	requestEditorSettings.tabWidth = bodyEdit->tabWidth();
	requestEditorSettings.lineNumbers = bodyEdit->lineNumbersVisible();
	responseEditorSettings.wordWrap = responseBody->wordWrap();
	responseEditorSettings.fontSize = responseBody->fontSize();
	responseEditorSettings.tabWidth = responseBody->tabWidth();
	responseEditorSettings.lineNumbers = responseBody->lineNumbersVisible();

	q->setBodyMode(FetchApiBodyMode::Json);
}

void FetchApiWidget::Private::updateBodyModeUi() {
	if (!bodyStack) {
		return;
	}

	switch (q->bodyMode()) {
	case FetchApiBodyMode::None:
		bodyStack->setCurrentWidget(bodyNoneLabel);
		break;
	case FetchApiBodyMode::Json:
		bodyStack->setCurrentWidget(bodyEdit);
		break;
	case FetchApiBodyMode::UrlEncoded:
		bodyStack->setCurrentWidget(formBodyEditor);
		break;
	case FetchApiBodyMode::Multipart:
		bodyStack->setCurrentWidget(multipartBodyEditor);
		break;
	}

	// «Редактировать запрос» имеет смысл только для JSON-тела: внешний
	// text-editor возвращает текст в `body`.
	if (auto* editButton = q->findChild<QToolButton*>(
		QStringLiteral("FetchEditRequestBody"))) {
		editButton->setEnabled(q->bodyMode() == FetchApiBodyMode::Json);
	}

	// «Авто»-язык запроса зависит от режима тела (JSON или обычный текст).
	applyRequestEditorSettings();
}

void FetchApiWidget::Private::createResponseBody() {
	QString text;
	if (responseBody) {
		text = responseBody->text();
	}

	auto* editor = new PagedTextEditor(responseBodyPage);
	editor->setObjectName(QStringLiteral("FetchResponseBody"));
	editor->setLanguageService(languages);
	editor->setReadOnly(true);
	editor->setWordWrap(false);
	editor->setLineNumbersVisible(false);
	editor->setPlaceholderText(FetchApiWidget::tr("Ответ сервера появится здесь..."));
	editor->setText(text);

	if (responseBody) {
		// Контейнер с кнопками остаётся на месте: меняется только сам
		// редактор (он пересоздаётся при появлении сервиса подсветки).
		responseBodyLayout->removeWidget(responseBody);
		responseBody->deleteLater();
	}

	responseBodyLayout->insertWidget(0, editor, 1);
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
	applyFontFamily(textEditor, settings.fontFamily);
	if (settings.fontSize > 0) {
		textEditor->setFontSize(settings.fontSize);
	}
	textEditor->setTabWidth(settings.tabWidth);
	textEditor->setLineNumbersVisible(settings.lineNumbers);
}

void FetchApiWidget::Private::applyRequestEditorSettings() {
	// Тело запроса — тот же PagedTextEditor, что и ответ: одинаковые
	// параметры (перенос, шрифт, номера строк, Ctrl+Scroll).
	if (bodyEdit) {
		bodyEdit->setWordWrap(requestEditorSettings.wordWrap);
		applyFontFamily(bodyEdit, requestEditorSettings.fontFamily);
		if (requestEditorSettings.fontSize > 0) {
			bodyEdit->setFontSize(requestEditorSettings.fontSize);
		}
		bodyEdit->setTabWidth(requestEditorSettings.tabWidth);
		bodyEdit->setLineNumbersVisible(requestEditorSettings.lineNumbers);
		bodyEdit->setFoldingEnabled(requestEditorSettings.folding);
		if (languages) {
			if (!requestEditorSettings.language.isEmpty()) {
				bodyEdit->setHighlightingLanguage(
					languages->language(requestEditorSettings.language));
			}
			else {
				// «Авто»: JSON-режим подсвечивается как JSON, формы — как
				// обычный текст.
				bodyEdit->setContentType(q->bodyMode() == FetchApiBodyMode::Json
					? QStringLiteral("application/json")
					: QStringLiteral("text/plain"));
			}
		}
	}

	// Текстовый вид заголовков, параметров и форм — тот же text-editor.
	applyKeyValueEditorSettings(headersEditor, requestEditorSettings);
	applyKeyValueEditorSettings(paramsEditor, requestEditorSettings);
	applyKeyValueEditorSettings(formBodyEditor, requestEditorSettings);
	applyKeyValueEditorSettings(multipartBodyEditor, requestEditorSettings);
}

void FetchApiWidget::Private::applyResponseEditorSettings() {
	if (!responseBody) {
		return;
	}

	responseBody->setWordWrap(responseEditorSettings.wordWrap);
	applyFontFamily(responseBody, responseEditorSettings.fontFamily);
	if (responseEditorSettings.fontSize > 0) {
		responseBody->setFontSize(responseEditorSettings.fontSize);
	}
	responseBody->setTabWidth(responseEditorSettings.tabWidth);
	responseBody->setLineNumbersVisible(responseEditorSettings.lineNumbers);
	responseBody->setFoldingEnabled(responseEditorSettings.folding);
	if (languages && !responseEditorSettings.language.isEmpty()) {
		responseBody->setHighlightingLanguage(
			languages->language(responseEditorSettings.language));
	}
	else if (languages && !lastResponseMime.isEmpty()) {
		// «Авто» после ручного выбора: возвращаем язык по Content-Type.
		if (!responseBody->setContentType(lastResponseMime)) {
			responseBody->setHighlightingEnabled(false);
		}
	}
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
	if (cancelButton) {
		cancelButton->setVisible(value);
	}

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
	lastResponseMime = mime;
	if (!responseBody->setContentType(mime)) {
		responseBody->setHighlightingEnabled(false);
	}

	// Ручной выбор языка в свойствах важнее языка из Content-Type.
	if (languages && !responseEditorSettings.language.isEmpty()) {
		responseBody->setHighlightingLanguage(
			languages->language(responseEditorSettings.language));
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
	options.setBodyMode(q->bodyMode());
	options.setBodyText(q->bodyText());
	options.setFormParameters(editorKeyValues(formBodyEditor));
	options.setMultipartParameters(editorKeyValues(multipartBodyEditor));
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

FetchApiBodyMode FetchApiWidget::bodyMode() const {
	if (!d->bodyModeCombo) {
		return FetchApiBodyMode::Json;
	}

	return static_cast<FetchApiBodyMode>(d->bodyModeCombo->currentData().toInt());
}

void FetchApiWidget::setBodyMode(FetchApiBodyMode mode) {
	if (!d->bodyModeCombo) {
		return;
	}

	const auto index = d->bodyModeCombo->findData(static_cast<int>(mode));
	if (index < 0) {
		return;
	}

	if (d->bodyModeCombo->currentIndex() == index) {
		d->updateBodyModeUi();
		return;
	}

	{
		const QSignalBlocker blocker(d->bodyModeCombo);
		d->bodyModeCombo->setCurrentIndex(index);
	}
	d->updateBodyModeUi();
	// Программная смена режима — тоже изменение запроса: документ обновит
	// переменную `body-mode`. Во время применения контекста запись
	// блокируется флагом документа.
	emit requestEdited();
}

QString FetchApiWidget::bodyText() const {
	return d->bodyEdit ? d->bodyEdit->text() : QString();
}

void FetchApiWidget::setBodyText(const QString& text) {
	if (!d->bodyEdit || d->bodyEdit->text() == text) {
		return;
	}

	d->bodyEdit->setText(text);
	// setText() у PagedTextEditor не отправляет contentChanged: документ
	// должен узнать об изменении извне так же, как при ручной правке.
	emit requestEdited();
}

QString FetchApiWidget::formBodyFormatted() const {
	return FetchApiFormat::formatKeyValues(Private::editorKeyValues(d->formBodyEditor));
}

void FetchApiWidget::setFormBodyFormatted(const QString& text) {
	d->formBodyEditor->setParameters(Private::toParameters(
		FetchApiFormat::parseKeyValues(text)));
	emit requestEdited();
}

QString FetchApiWidget::multipartBodyFormatted() const {
	return FetchApiFormat::formatKeyValues(
		Private::editorKeyValues(d->multipartBodyEditor));
}

void FetchApiWidget::setMultipartBodyFormatted(const QString& text) {
	d->multipartBodyEditor->setParameters(Private::toParameters(
		FetchApiFormat::parseKeyValues(text)));
	emit requestEdited();
}

QString FetchApiWidget::currentBodyText() const {
	switch (bodyMode()) {
	case FetchApiBodyMode::Json:
		return bodyText();
	case FetchApiBodyMode::UrlEncoded:
		return formBodyFormatted();
	case FetchApiBodyMode::Multipart:
		return multipartBodyFormatted();
	case FetchApiBodyMode::None:
		return {};
	}

	return {};
}

QString FetchApiWidget::responseBodyText() const {
	return d->responseBody ? d->responseBody->text() : QString();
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

QString FetchApiWidget::requestHighlightLanguage() const {
	if (!d->bodyEdit) {
		return {};
	}

	const auto* language = d->bodyEdit->highlightingLanguage();
	return language ? language->info.id : QString();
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

QString FetchApiWidget::responseHighlightLanguage() const {
	if (!d->responseBody) {
		return {};
	}

	const auto* language = d->responseBody->highlightingLanguage();
	return language ? language->info.id : QString();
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
	if (d->bodyEdit) {
		d->bodyEdit->setLanguageService(service);
	}
	if (d->headersEditor) {
		d->headersEditor->setLanguageService(service);
	}
	if (d->paramsEditor) {
		d->paramsEditor->setLanguageService(service);
	}
	if (d->formBodyEditor) {
		d->formBodyEditor->setLanguageService(service);
	}
	if (d->multipartBodyEditor) {
		d->multipartBodyEditor->setLanguageService(service);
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

QString FetchApiWidget::currentRequestId() const {
	return d->currentRequestId;
}

void FetchApiWidget::cancelRequest() {
	if (!d->busy || d->currentRequestId.isEmpty() || !d->service) {
		return;
	}

	d->service->cancelRequest(d->currentRequestId);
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
	d->currentRequestId.clear();
	d->setBusy(true);
	d->statusLabel->setProperty("state", QString());
	refreshStyle(d->statusLabel);
	d->statusLabel->setText(tr("Отправка: %1").arg(options.describe()));
	emit requestStarted();

	QPointer<FetchApiWidget> self(this);
	QString requestId;
	const bool started = d->service->execute(options,
		[self](const FetchApiResult& result) {
			if (!self) {
				return;
			}

			self->d->currentRequestId.clear();
			self->d->setBusy(false);
			self->showResult(result);
			emit self->requestFinished(result);
			if (result.failed && !result.cancelled) {
				emit self->requestFailed(result.errorMessage());
			}
		},
		[self](qint64 received, qint64 total) {
			if (!self) {
				return;
			}

			self->showProgress(received, total);
			emit self->downloadProgress(received, total);
		},
		&requestId);

	if (started) {
		d->currentRequestId = requestId;
	}
	else {
		d->currentRequestId.clear();
		const auto message = d->service->lastError();
		showError(message);
		emit requestFailed(message);
	}
}

void FetchApiWidget::showResult(const FetchApiResult& result) {
	d->setBusy(false);

	d->statusLabel->setProperty("state", result.cancelled ? QString()
		: (result.failed ? QStringLiteral("error") : QStringLiteral("success")));
	refreshStyle(d->statusLabel);

	const auto status = result.cancelled ? tr("Отменено")
		: (result.statusCode > 0
			? QStringLiteral("%1 %2").arg(result.statusCode).arg(result.statusText).trimmed()
			: tr("Ошибка"));
	d->statusLabel->setText(status);
	d->statusLabel->setToolTip(result.failed
		? result.errorMessage()
		: result.url.toString());

	d->timeLabel->setText(tr("Time: %1 ms").arg(result.elapsedMs));
	d->sizeLabel->setText(tr("Size: %1").arg(Private::formatBytes(result.size)));

	if (result.cancelled) {
		// Отмена не даёт нового тела: прежний ответ в редакторе сохраняется.
		d->progressBar->setRange(0, 100);
		d->progressBar->setValue(0);
		d->progressBar->setProperty("state", QString());
		refreshStyle(d->progressBar);
		return;
	}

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
