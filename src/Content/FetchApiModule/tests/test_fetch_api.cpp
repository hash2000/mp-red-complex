#include "Content/FetchApiModule/documents/fetch_api_document.h"
#include "Content/FetchApiModule/documents/fetch_api_document_metadata.h"
#include "Content/FetchApiModule/models/fetch_api_header.h"
#include "Content/FetchApiModule/models/fetch_api_result.h"
#include "Content/FetchApiModule/models/fetch_opt.h"
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/FetchApiModule/services/fetch_service.h"
#include "Content/FetchApiModule/widgets/fetch_api_widget.h"
#include "Content/FetchApiModule/widgets/fetch_header_dialog.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/key_value/key_value_editor_widget.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/ui/main_window/new_document_dialog.h"
#include "Libs/Base/background_task_registry.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/Resources/resources.h"
#include "basewidgets/test_language_database.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QToolButton>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QTextOption>
#include <QToolButton>
#include <QUrlQuery>
#include <QtTest/QtTest>

#include <memory>
#include <vector>

namespace {

/// Значение из карты пар «имя → значение» (пустая строка, если нет).
QString valueOf(const FetchApiKeyValues& values, const QString& name) {
	const auto it = values.find(name);
	return it == values.end() ? QString() : it->second;
}

std::shared_ptr<CommandContext> makeGlobalContext() {
	return std::make_shared<CommandContext>(nullptr, nullptr, QString());
}

/// Редактор свойства по идентификатору в PropertiesListWidget.
QWidget* findPropertyEditor(QWidget* root, const QString& id) {
	for (auto* child : root->findChildren<QWidget*>()) {
		if (child->property("propertyId").toString() != id) {
			continue;
		}

		// propertyId носит и подпись строки: редактор — не QLabel, а его
		// дочерние виджеты тоже получают идентификатор, поэтому берём
		// первый подходящий элемент без родителя-носителя этого же id.
		if (qobject_cast<QLabel*>(child)) {
			continue;
		}

		auto* parent = child->parentWidget();
		if (parent && parent != root
			&& parent->property("propertyId").toString() == id) {
			continue;
		}

		return child;
	}

	return nullptr;
}

/// Кнопка ленты с указанной подписью.
RibbonButton* findRibbonButton(QWidget* root, const QString& label) {
	for (auto* button : root->findChildren<RibbonButton*>()) {
		if (button->label() == label) {
			return button;
		}
	}

	return nullptr;
}

/// Группа свойств по идентификатору (nullptr — группы нет).
const DocumentPropertyGroup* findPropertyGroup(
	const QList<DocumentPropertyGroup>& groups, const QString& id) {
	for (const auto& group : groups) {
		if (group.id == id) {
			return &group;
		}
	}

	return nullptr;
}

/// Флажок внутри редактора свойства типа Boolean.
QCheckBox* findPropertyCheckBox(QWidget* root, const QString& id) {
	auto* container = findPropertyEditor(root, id);
	return container ? container->findChild<QCheckBox*>() : nullptr;
}

/// Контроллер без команд и сервисов: нужен только глобальный контекст
/// с описанием типа базы `fetch_api`.
class TestController final : public CommandController {
public:
	explicit TestController(Resources* resources)
		: CommandController(resources) {
	}

	~TestController() override = default;

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return nullptr;
	}

private:
	void initContext() override {
	}
};

/// Временная база `fetch_api` с миграциями из эталонной конфигурации.
///
/// Позволяет проверить справочник заголовков на настоящей схеме: миграции
/// применяются при открытии соединения, стандартный набор приходит из сида.
class FetchApiDatabase {
public:
	FetchApiDatabase() {
		if (!temporary.isValid()) {
			errorText = QStringLiteral("Не удалось создать временный каталог");
			return;
		}

		const QDir root(temporary.path());
		resources.Directories.set(QStringLiteral("path.profile"), root.path());
		if (!QDir().mkpath(root.filePath(QStringLiteral("profiles")))) {
			errorText = QStringLiteral("Не удалось создать каталог профилей");
			return;
		}

		resources.Directories.set(QStringLiteral("path.profiles"),
			root.filePath(QStringLiteral("profiles")));
		resources.Directories.set(QStringLiteral("path.databases"),
			root.filePath(QStringLiteral("data")));
		resources.Directories.set(QStringLiteral("path.configurations"),
			QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)));
		if (!resources.selectProfile(QStringLiteral("default"))) {
			errorText = QStringLiteral("Не удалось выбрать временный профиль");
			return;
		}

		controller = std::make_unique<TestController>(&resources);
		auto databaseContext = controller->globalContext()->createScopedContext(
			QStringLiteral("database"));
		auto typesContext = databaseContext->createScopedContext(QStringLiteral("types"));
		auto fetchContext = typesContext->createScopedContext(QStringLiteral("fetch_api"));
		contexts.push_back(databaseContext);
		contexts.push_back(typesContext);
		contexts.push_back(fetchContext);

		const auto rootPath = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR);
		const auto readSql = [&rootPath](const QString& name) {
			QFile file(rootPath
				+ QStringLiteral("/database_types/migrations/fetch_api/") + name);
			if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
				return QString();
			}
			return QString::fromUtf8(file.readAll());
		};

		QVariantList migrations;
		const auto addMigration = [&migrations](qint64 version, const QString& description,
			const QString& up, const QString& down) {
			QVariantMap migration;
			migration.insert(QStringLiteral("version"), QVariant::fromValue<qint64>(version));
			migration.insert(QStringLiteral("description"), description);
			migration.insert(QStringLiteral("up"), up);
			migration.insert(QStringLiteral("down"), down);
			migrations.append(migration);
		};
		addMigration(20261128090000LL, QStringLiteral("Initialize database"),
			readSql(QStringLiteral("20261128090000-up-Initialize-database.sql")),
			readSql(QStringLiteral("20261128090000-down.sql")));
		addMigration(20261202190000LL, QStringLiteral("Add known headers"),
			readSql(QStringLiteral("20261202190000-up-Add-known-headers.sql")),
			readSql(QStringLiteral("20261202190000-down.sql")));

		fetchContext->setVariable(QStringLiteral("encrypted"), false);
		fetchContext->setVariable(QStringLiteral("migrations"), migrations);
		fetchContext->setVariable(QStringLiteral("wal.checkInterval"), 60000);
		fetchContext->setVariable(QStringLiteral("wal.maxSizeMb"), 40);

		databases = std::make_unique<DatabasesService>(
			&resources, controller->globalContext());
	}

	~FetchApiDatabase() = default;

	bool isValid() const {
		return errorText.isEmpty();
	}

	QString error() const {
		return errorText;
	}

	DatabasesService* service() const {
		return databases.get();
	}

private:
	QTemporaryDir temporary;
	Resources resources;
	std::unique_ptr<TestController> controller;
	std::vector<std::shared_ptr<CommandContext>> contexts;
	std::unique_ptr<DatabasesService> databases;
	QString errorText;
};

} // namespace

class TestFetchApi : public QObject {
	Q_OBJECT

private slots:
	void keyValuesParsing();
	void methodConversions();
	void sslPolicyConversions();
	void handlerConversions();

	void requestBuilding();
	void requestKeepsExplicitContentType();
	void requestKeepsEmptyParameter();
	void requestAppliesTimeouts();
	void bodyModesBuildRequest();
	void widgetBodyModesKeepValues();
	void widgetBodyActionButtons();

	void resultInContext();
	void resultErrorInContext();
	void resultCookies();
	void resultDecodesCharset();

	void serviceValidation();
	void serviceExecutesRequest();
	void serviceCancelsRequest();
	void documentCancelsRequestViaButtonAndBackgroundTasks();
	void globalFontSizeAppliesToDocumentEditors();

	void widgetParameterRoundTrip();
	void widgetAuthentication();
	void widgetShowsResult();
	void widgetShowsResponseInTextEditor();
	void keyValuesTextFormat();
	void headerDialogUsesStandardSet();
	void headersServiceFallsBackToStandardSet();
	void headersServiceReadsAndWritesDatabase();

	void documentExposesSendProperties();
	void documentRequestPropertiesChangeWidget();
	void documentRequestPropertiesWriteContext();
	void documentHeadersBidirectional();
	void documentTitleIsAddressAndLocationIsAssembledUrl();
	void documentRestoresTitleAndBody();
	void documentRestoresParams();
	void documentWritesTitleAndBody();
	void documentEditorPropertyGroups();
	void documentPropertiesFieldSurvivesEditorRebuild();
	void documentEditorSettingsInContext();
	void documentRibbonExpandedByDefault();
	void metadataContainsHeaders();
	void metadataRestoreVariables();
	void documentRibbonSendsRequest();
	void externalRequestBodyEditorKeepsLanguageBufferAndSave();
	void externalResponseCopyKeepsContentTypeLanguage();
};

void TestFetchApi::keyValuesParsing() {
	const auto semicolon = FetchApiFormat::parseKeyValues(QStringLiteral("a=1; b=2; c="));
	QCOMPARE(static_cast<int>(semicolon.size()), 3);
	QCOMPARE(valueOf(semicolon, QStringLiteral("a")), QStringLiteral("1"));
	QCOMPARE(valueOf(semicolon, QStringLiteral("b")), QStringLiteral("2"));
	QCOMPARE(valueOf(semicolon, QStringLiteral("c")), QString());

	const auto lines = FetchApiFormat::parseKeyValues(
		QStringLiteral("Content-Type: application/json\nX-Url: https://host/path"));
	QCOMPARE(static_cast<int>(lines.size()), 2);
	QCOMPARE(valueOf(lines, QStringLiteral("Content-Type")), QStringLiteral("application/json"));
	QCOMPARE(valueOf(lines, QStringLiteral("X-Url")), QStringLiteral("https://host/path"));

	const auto query = FetchApiFormat::parseKeyValues(QStringLiteral("?page=2&size=10"));
	QCOMPARE(static_cast<int>(query.size()), 2);
	QCOMPARE(valueOf(query, QStringLiteral("page")), QStringLiteral("2"));

	const auto commented = FetchApiFormat::parseKeyValues(
		QStringLiteral("# заголовок\nAccept: text/plain"));
	QCOMPARE(static_cast<int>(commented.size()), 1);
	QCOMPARE(valueOf(commented, QStringLiteral("Accept")), QStringLiteral("text/plain"));

	// Обратное форматирование читается тем же разбором.
	const auto restored = FetchApiFormat::parseKeyValues(FetchApiFormat::formatKeyValues(lines));
	QCOMPARE(static_cast<int>(restored.size()), 2);
	QCOMPARE(valueOf(restored, QStringLiteral("X-Url")), QStringLiteral("https://host/path"));

	// В записи `имя: значение` `&` и `;` внутри значения не разрывают пару:
	// query-параметры восстанавливаются из `params` без потери части URL.
	const auto urlValue = QStringLiteral("https://host/cb?a=1&b=2;c");
	const FetchApiKeyValues single{{ QStringLiteral("redirect"), urlValue }};
	const auto singleRestored = FetchApiFormat::parseKeyValues(
		FetchApiFormat::formatKeyValues(single));
	QCOMPARE(singleRestored, single);

	const auto bareSemicolon = FetchApiFormat::parseKeyValues(
		QStringLiteral("filter: a=1;b=2"));
	QCOMPARE(static_cast<int>(bareSemicolon.size()), 1);
	QCOMPARE(valueOf(bareSemicolon, QStringLiteral("filter")), QStringLiteral("a=1;b=2"));
}

void TestFetchApi::methodConversions() {
	QCOMPARE(Format<FetchApiMethod>::format(FetchApiMethod::Get), QStringLiteral("GET"));
	QCOMPARE(Format<FetchApiMethod>::format(FetchApiMethod::Patch), QStringLiteral("PATCH"));

	QVERIFY(From<FetchApiMethod>::from(QStringLiteral("post")).has_value());
	QCOMPARE(*From<FetchApiMethod>::from(QStringLiteral("PoSt")), FetchApiMethod::Post);
	QCOMPARE(*From<FetchApiMethod>::from(QStringLiteral(" head ")), FetchApiMethod::Head);
	QVERIFY(!From<FetchApiMethod>::from(QStringLiteral("options")).has_value());
}

void TestFetchApi::sslPolicyConversions() {
	QCOMPARE(Format<FetchApiSslPolicy>::format(FetchApiSslPolicy::TrustCustomCa),
		QStringLiteral("trust-custom-ca"));
	QVERIFY(From<FetchApiSslPolicy>::from(QStringLiteral("ignore-errors")).has_value());
	QCOMPARE(*From<FetchApiSslPolicy>::from(QStringLiteral("TRUST_CUSTOM_CA")),
		FetchApiSslPolicy::TrustCustomCa);
	QCOMPARE(*From<FetchApiSslPolicy>::from(QString()), FetchApiSslPolicy::Strict);
	QVERIFY(!From<FetchApiSslPolicy>::from(QStringLiteral("weak")).has_value());
}

void TestFetchApi::handlerConversions() {
	QCOMPARE(Format<FetchApiHandlerType>::format(FetchApiHandlerType::Rest),
		QStringLiteral("rest"));
	QCOMPARE(*From<FetchApiHandlerType>::from(QString()), FetchApiHandlerType::Rest);
	QCOMPARE(*From<FetchApiHandlerType>::from(QStringLiteral("REST")),
		FetchApiHandlerType::Rest);
	QVERIFY(!From<FetchApiHandlerType>::from(QStringLiteral("grpc")).has_value());
}

void TestFetchApi::requestBuilding() {
	FetchApiOpt options(QStringLiteral("example.com/api"),
		{ { QStringLiteral("q"), QStringLiteral("hello world") } },
		{ { QStringLiteral("X-Test"), QStringLiteral("1") } });

	QVERIFY(options.setMethod(QStringLiteral("post")));
	QVERIFY(options.setHandler(QStringLiteral("rest")));
	options.setBodyText(QStringLiteral(R"({"b":2,"a":1})"));

	QVERIFY(options.isValid());
	QCOMPARE(QString::fromLatin1(options.httpMethodName()), QStringLiteral("POST"));
	QCOMPARE(options.describe(),
		QStringLiteral("POST example.com/api"));

	const auto request = options.request();
	QCOMPARE(request.url().scheme(), QStringLiteral("https"));
	QCOMPARE(request.url().host(), QStringLiteral("example.com"));
	QCOMPARE(request.url().path(), QStringLiteral("/api"));

	const QUrlQuery query(request.url());
	QVERIFY(query.hasQueryItem(QStringLiteral("q")));
	QCOMPARE(query.queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded),
		QStringLiteral("hello world"));

	QCOMPARE(QString::fromUtf8(request.rawHeader("X-Test")), QStringLiteral("1"));

	// Тело без явного Content-Type: JSON определяется по содержимому.
	QCOMPARE(QString::fromUtf8(request.rawHeader("Content-Type")),
		QStringLiteral("application/json"));
}

void TestFetchApi::requestKeepsExplicitContentType() {
	FetchApiOpt options(QStringLiteral("https://example.com"),
		{}, { { QStringLiteral("Content-Type"), QStringLiteral("text/plain") } });
	options.setBodyText(QStringLiteral(R"({"a":1})"));

	const auto request = options.request();
	QCOMPARE(QString::fromUtf8(request.rawHeader("Content-Type")),
		QStringLiteral("text/plain"));
}

void TestFetchApi::requestKeepsEmptyParameter() {
	FetchApiOpt options(QStringLiteral("https://example.com/items"),
		{ { QStringLiteral("flag"), QString() } });

	const QUrlQuery query(options.request().url());
	QVERIFY(query.hasQueryItem(QStringLiteral("flag")));
	QCOMPARE(query.queryItemValue(QStringLiteral("flag")), QString());
}

void TestFetchApi::resultInContext() {
	auto global = makeGlobalContext();
	auto document = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));
	QSignalSpy events(document.get(), &CommandContext::eventFired);

	FetchApiResult result;
	result.requestId = QStringLiteral("request-1");
	result.method = FetchApiMethod::Post;
	result.location = QStringLiteral("https://api.example.com/items");
	result.url = QUrl(result.location);
	result.statusCode = 201;
	result.statusText = QStringLiteral("Created");
	result.data = QByteArray(R"({"ok":true})");
	result.headers.append(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
	result.failed = false;
	result.elapsedMs = 12;
	result.size = result.data.size();

	result.applyToContext(*document);

	QVERIFY(result.isSuccess());
	QVERIFY(!result.isHttpError());
	QCOMPARE(document->variable(QStringLiteral("data")).toString(),
		QString::fromUtf8(result.data));
	QCOMPARE(document->variable(QStringLiteral("content-type")).toString(),
		QStringLiteral("application/json"));
	QVERIFY(document->variable(QStringLiteral("response-headers")).toString()
		.contains(QStringLiteral("Content-Type: application/json")));
	QCOMPARE(document->variable(QStringLiteral("status-code")).toInt(), 201);
	QCOMPARE(document->variable(QStringLiteral("status-text")).toString(),
		QStringLiteral("Created"));
	QCOMPARE(document->variable(QStringLiteral("error")).toString(), QString());
	QCOMPARE(document->variable(QStringLiteral("error-code")).toInt(), 0);
	QCOMPARE(document->variable(QStringLiteral("elapsed-ms")).toLongLong(), 12LL);
	QCOMPARE(document->variable(QStringLiteral("size")).toLongLong(),
		static_cast<qlonglong>(result.size));
	QCOMPARE(document->variable(QStringLiteral("method")).toString(),
		QStringLiteral("POST"));
	QCOMPARE(document->variableMimeType(QStringLiteral("data")),
		QStringLiteral("application/json"));
	// Адрес ответа пишется отдельно и location не подменяет.
	QCOMPARE(document->variable(QStringLiteral("response-url")).toString(),
		QStringLiteral("https://api.example.com/items"));
	QVERIFY(!document->hasVariable(QStringLiteral("location")));

	QCOMPARE(events.count(), 1);
	QCOMPARE(events.takeFirst().at(0).toString(), FetchApiResult::completeEventName());
}

void TestFetchApi::requestAppliesTimeouts() {
	FetchApiOpt options(QStringLiteral("https://example.com"));

	// Без настроек действует умолчание сервиса: модель значение не задаёт.
	QCOMPARE(options.timeoutMs(), -1);
	QCOMPARE(options.connectionTimeoutMs(), -1);

	// 0 — бесконечно: тайм-аут явно отключён.
	options.setTimeoutMs(0);
	QCOMPARE(options.request().transferTimeout(), 0);

	options.setTimeoutMs(2500);
	QCOMPARE(options.request().transferTimeout(), 2500);

	options.setConnectionTimeoutMs(0);
	options.setConnectionTimeoutMs(700);
	QCOMPARE(options.connectionTimeoutMs(), 700);
}

void TestFetchApi::bodyModesBuildRequest() {
	FetchApiOpt options(QStringLiteral("https://example.com/items"));

	// JSON — историческое поведение: тело из `body`.
	options.setBodyMode(FetchApiBodyMode::Json);
	options.setBodyText(QStringLiteral(R"({"a":1})"));
	QCOMPARE(QString::fromUtf8(options.requestBody()), QStringLiteral(R"({"a":1})"));
	QCOMPARE(QString::fromUtf8(options.request().rawHeader("Content-Type")),
		QStringLiteral("application/json"));

	// x-www-form-urlencoded: пары из своей переменной, свой Content-Type.
	options.setBodyMode(FetchApiBodyMode::UrlEncoded);
	options.setFormParameters({ { QStringLiteral("a"), QStringLiteral("1") },
		{ QStringLiteral("b"), QStringLiteral("2") } });
	QCOMPARE(QString::fromUtf8(options.requestBody()), QStringLiteral("a=1&b=2"));
	QVERIFY(QString::fromUtf8(options.request().rawHeader("Content-Type"))
		.startsWith(QStringLiteral("application/x-www-form-urlencoded")));

	// multipart: граница в заголовке и теле одна и та же.
	options.setBodyMode(FetchApiBodyMode::Multipart);
	options.setMultipartParameters({ { QStringLiteral("m"), QStringLiteral("v") } });
	const auto multipartBody = QString::fromUtf8(options.requestBody());
	QVERIFY2(multipartBody.contains(QStringLiteral("name=\"m\"")),
		qPrintable(multipartBody));
	const auto multipartType = QString::fromUtf8(
		options.request().rawHeader("Content-Type"));
	QVERIFY(multipartType.startsWith(QStringLiteral("multipart/form-data; boundary=")));
	QVERIFY(multipartBody.startsWith(QStringLiteral("--")
		+ multipartType.mid(multipartType.indexOf(QStringLiteral("boundary="))
			+ QStringLiteral("boundary=").size())));

	// none: тело не отправляется, Content-Type не навязывается.
	options.setBodyMode(FetchApiBodyMode::None);
	QVERIFY(options.requestBody().isEmpty());
	QVERIFY(options.request().rawHeader("Content-Type").isEmpty());

	// Данные JSON и формы не стираются переключением режима.
	QCOMPARE(QString::fromUtf8(options.body()), QStringLiteral(R"({"a":1})"));
	QCOMPARE(options.formParameters().size(), size_t(2));
	QCOMPARE(options.multipartParameters().size(), size_t(1));
}

void TestFetchApi::widgetBodyModesKeepValues() {
	FetchApiWidget widget(nullptr);

	auto* mode = widget.findChild<QComboBox*>(QStringLiteral("FetchBodyModeCombo"));
	QVERIFY(mode);
	QCOMPARE(mode->count(), 4);

	widget.setBodyText(QStringLiteral(R"({"json":true})"));
	widget.setFormBodyFormatted(QStringLiteral("a: 1\nb: 2"));
	widget.setMultipartBodyFormatted(QStringLiteral("c: 3"));

	widget.setBodyMode(FetchApiBodyMode::UrlEncoded);
	QCOMPARE(widget.bodyMode(), FetchApiBodyMode::UrlEncoded);
	QCOMPARE(widget.currentBodyText(), QStringLiteral("a: 1\nb: 2"));

	widget.setBodyMode(FetchApiBodyMode::Multipart);
	QCOMPARE(widget.currentBodyText(), QStringLiteral("c: 3"));

	widget.setBodyMode(FetchApiBodyMode::None);
	QVERIFY(widget.currentBodyText().isEmpty());

	// Переключение режима не стирает содержимое других редакторов.
	widget.setBodyMode(FetchApiBodyMode::Json);
	QCOMPARE(widget.bodyText(), QStringLiteral(R"({"json":true})"));
	QCOMPARE(widget.formBodyFormatted(), QStringLiteral("a: 1\nb: 2"));
	QCOMPARE(widget.multipartBodyFormatted(), QStringLiteral("c: 3"));
}

void TestFetchApi::widgetBodyActionButtons() {
	FetchApiWidget widget(nullptr);

	auto* edit = widget.findChild<QToolButton*>(
		QStringLiteral("FetchEditRequestBody"));
	auto* copyDocument = widget.findChild<QToolButton*>(
		QStringLiteral("FetchCopyRequestBodyToDocument"));
	auto* copyClipboard = widget.findChild<QToolButton*>(
		QStringLiteral("FetchCopyRequestBodyToClipboard"));
	auto* copyResponse = widget.findChild<QToolButton*>(
		QStringLiteral("FetchCopyResponseToDocument"));
	QVERIFY(edit);
	QVERIFY(copyDocument);
	QVERIFY(copyClipboard);
	QVERIFY(copyResponse);
	QVERIFY(edit->toolTip().contains(QStringLiteral("редактор")));

	// Внешний редактор имеет смысл только для JSON-тела.
	widget.setBodyMode(FetchApiBodyMode::Json);
	QVERIFY(edit->isEnabled());
	widget.setBodyMode(FetchApiBodyMode::UrlEncoded);
	QVERIFY(!edit->isEnabled());
}

void TestFetchApi::resultDecodesCharset() {
	FetchApiResult result;
	result.headers.append(QStringLiteral("Content-Type"),
		QStringLiteral("text/plain; charset=utf-16le"));

	const auto text = QStringLiteral("hello");
	QByteArray data;
	data.append(reinterpret_cast<const char*>(text.utf16()),
		static_cast<qsizetype>(text.size() * 2));
	result.data = data;

	QCOMPARE(result.mimeType(), QStringLiteral("text/plain"));
	QCOMPARE(result.charset(), QStringLiteral("utf-16le"));
	QCOMPARE(result.text(), text);

	// Неизвестная кодировка — UTF-8.
	result.headers.clear();
	result.headers.append(QStringLiteral("Content-Type"),
		QStringLiteral("text/plain; charset=unknown-xyz"));
	const auto utf8 = QStringLiteral("привет");
	result.data = utf8.toUtf8();
	QCOMPARE(result.charset(), QStringLiteral("unknown-xyz"));
	QCOMPARE(result.text(), utf8);

	// Без Content-Type — mime-тип пустой, текст читается как UTF-8.
	result.headers.clear();
	QCOMPARE(result.mimeType(), QString());
	QCOMPARE(result.text(), utf8);
}

void TestFetchApi::resultErrorInContext() {
	auto global = makeGlobalContext();
	auto document = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	FetchApiResult result;
	result.statusCode = 500;
	result.statusText = QStringLiteral("Internal Server Error");
	result.data = QByteArray("failure");
	result.failed = true;
	result.errorString = QStringLiteral("HTTP 500 Internal Server Error");

	result.applyToContext(*document);

	QVERIFY(!result.isSuccess());
	QVERIFY(result.isHttpError());
	QCOMPARE(document->variable(QStringLiteral("error")).toString(),
		result.errorString);
	QCOMPARE(document->variable(QStringLiteral("data")).toString(),
		QStringLiteral("failure"));
}

void TestFetchApi::resultCookies() {
	FetchApiResult result;
	result.headers.append(QStringLiteral("Set-Cookie"),
		QStringLiteral("sid=abc; Path=/; HttpOnly"));
	result.headers.append(QStringLiteral("Set-Cookie"),
		QStringLiteral("theme=dark; Path=/"));

	const auto cookies = result.cookies();
	QCOMPARE(static_cast<int>(cookies.size()), 2);
	QCOMPARE(cookies.at(0).first, QStringLiteral("sid"));
	QVERIFY(cookies.at(0).second.contains(QStringLiteral("Path=/")));
	QCOMPARE(cookies.at(1).first, QStringLiteral("theme"));
}

void TestFetchApi::serviceValidation() {
	FetchApiService service(nullptr);
	QVERIFY(service.lastError().isEmpty());
	QCOMPARE(service.pendingRequests(), 0);

	bool called = false;
	FetchApiOpt empty;
	QVERIFY(!service.execute(empty, [&called](const FetchApiResult&) { called = true; }));
	QVERIFY(!service.lastError().isEmpty());
	QVERIFY(!called);

	FetchApiOpt invalidHost(QStringLiteral("http://"));
	QVERIFY(!invalidHost.isValid());
	QVERIFY(!service.execute(invalidHost, [&called](const FetchApiResult&) { called = true; }));

	// Политика Trust custom CA без сертификата отклоняется до отправки.
	FetchApiOpt trustCa(QStringLiteral("https://example.com"));
	trustCa.setSslPolicy(FetchApiSslPolicy::TrustCustomCa);
	QVERIFY(!service.execute(trustCa, [&called](const FetchApiResult&) { called = true; }));
	QVERIFY(service.lastError().contains(QStringLiteral("CA")));
	QCOMPARE(service.pendingRequests(), 0);
	QVERIFY(!called);
}

void TestFetchApi::serviceExecutesRequest() {
	// Минимальный HTTP-сервер: принимает один запрос и отвечает JSON-ом.
	QTcpServer server;
	QVERIFY(server.listen(QHostAddress::LocalHost, 0));

	QByteArray received;
	bool responded = false;
	QObject::connect(&server, &QTcpServer::newConnection, &server,
		[&server, &received, &responded]() {
			auto* socket = server.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket,
				[socket, &received, &responded]() {
					received += socket->readAll();
					if (responded) {
						return;
					}

					// Отвечаем, когда пришли заголовки и всё тело запроса.
					const int headerEnd = received.indexOf("\r\n\r\n");
					if (headerEnd < 0) {
						return;
					}

					const auto headers = received.left(headerEnd);
					const auto lowerHeaders = headers.toLower();
					int contentLength = 0;
					const int lengthPos = lowerHeaders.indexOf("content-length:");
					if (lengthPos >= 0) {
						const int lineEnd = lowerHeaders.indexOf("\r\n", lengthPos);
						const auto value = headers.mid(lengthPos + 15,
							lineEnd < 0 ? -1 : lineEnd - lengthPos - 15).trimmed();
						contentLength = value.toInt();
					}

					if (received.size() - headerEnd - 4 < contentLength) {
						return;
					}

					responded = true;

					const QByteArray body = R"({"ok":true})";
					const QByteArray response =
						"HTTP/1.1 200 OK\r\n"
						"Content-Type: application/json\r\n"
						"Set-Cookie: sid=abc; Path=/\r\n"
						"Content-Length: " + QByteArray::number(body.size()) + "\r\n"
						"Connection: close\r\n\r\n" + body;

					socket->write(response);
					socket->flush();
					socket->disconnectFromHost();
				});
		});

	FetchApiService service(nullptr);
	FetchApiOpt options(QStringLiteral("http://127.0.0.1:%1/test")
		.arg(server.serverPort()));
	QVERIFY(options.setMethod(QStringLiteral("post")));
	options.setHeadersFormatted(QStringLiteral("X-Test: 1"));
	options.setBodyText(QStringLiteral(R"({"a":1})"));

	FetchApiResult result;
	bool finished = false;
	const bool started = service.execute(options,
		[&result, &finished](const FetchApiResult& value) {
			result = value;
			finished = true;
		});
	QVERIFY(started);
	QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);

	QVERIFY2(!result.failed, qPrintable(result.errorMessage()));
	QCOMPARE(result.statusCode, 200);
	QCOMPARE(result.statusText, QStringLiteral("OK"));
	QCOMPARE(result.text(), QStringLiteral(R"({"ok":true})"));
	QCOMPARE(result.contentType(), QStringLiteral("application/json"));
	QCOMPARE(static_cast<int>(result.cookies().size()), 1);
	QCOMPARE(result.cookies().first().first, QStringLiteral("sid"));
	QCOMPARE(result.size, static_cast<qint64>(11));

	QVERIFY(received.startsWith("POST /test HTTP/1.1"));
	QVERIFY(received.contains("X-Test: 1"));
	QVERIFY(received.contains("Content-Type: application/json"));
	QVERIFY(received.endsWith(R"({"a":1})"));
}

void TestFetchApi::serviceCancelsRequest() {
	QTcpServer server;
	QVERIFY(server.listen(QHostAddress::LocalHost, 0));

	// Сервер принимает соединение и молчит: ответ придёт только после abort().
	QList<QTcpSocket*> sockets;
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, &sockets]() {
		while (auto* socket = server.nextPendingConnection()) {
			socket->setParent(&server);
			sockets.append(socket);
		}
	});

	FetchApiService service(nullptr);
	FetchApiOpt options(QStringLiteral("http://127.0.0.1:%1/slow")
		.arg(server.serverPort()));
	options.setTimeoutMs(0);
	options.setConnectionTimeoutMs(0);

	FetchApiResult result;
	bool finished = false;
	QString requestId;
	const bool started = service.execute(options,
		[&result, &finished](const FetchApiResult& value) {
			result = value;
			finished = true;
		}, nullptr, &requestId);
	QVERIFY(started);
	QVERIFY(!requestId.isEmpty());
	QCOMPARE(service.pendingRequests(), 1);

	QVERIFY(service.cancelRequest(requestId));
	QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
	QVERIFY(result.failed);
	QVERIFY(result.cancelled);
	QCOMPARE(result.errorMessage(), QStringLiteral("Запрос отменён"));
	QTRY_COMPARE(service.pendingRequests(), 0);
	QVERIFY(!service.cancelRequest(requestId));
	QVERIFY(!service.cancelRequest(QStringLiteral("no-such-request")));
}

void TestFetchApi::documentCancelsRequestViaButtonAndBackgroundTasks() {
	QTcpServer server;
	QVERIFY(server.listen(QHostAddress::LocalHost, 0));
	QObject::connect(&server, &QTcpServer::newConnection, &server, [&server]() {
		while (auto* socket = server.nextPendingConnection()) {
			socket->setParent(&server);
		}
	});

	Resources resources;
	TestController controller(&resources);
	FetchApiService service(nullptr);
	FetchApiDocument document(&service);
	auto context = controller.globalContext()->createDocumentContext(
		QStringLiteral("fetch-cancel"));
	document.setContext(context);
	document.widget()->setLocation(QStringLiteral("http://127.0.0.1:%1/slow")
		.arg(server.serverPort()));
	document.widget()->setTimeoutMs(0);
	document.widget()->setConnectionTimeoutMs(0);

	auto* send = findRibbonButton(&document, QStringLiteral("📨"));
	auto* cancel = document.findChild<RibbonButton*>(
		QStringLiteral("FetchCancelRequestButton"));
	auto* inlineCancel = document.widget()->findChild<QToolButton*>(
		QStringLiteral("FetchCancelButton"));
	QVERIFY(send && cancel && inlineCancel);
	QVERIFY(!cancel->isEnabled());
	QVERIFY(inlineCancel->isHidden());

	QSignalSpy failedSpy(document.widget(), &FetchApiWidget::requestFailed);
	auto* tasks = controller.backgroundTasks();
	QVERIFY(tasks);

	// 1) Отмена кнопкой реестра фоновых задач (панель статус-бара).
	send->mainButton()->click();
	QVERIFY(document.widget()->isBusy());
	QVERIFY(!send->isEnabled());
	QVERIFY(cancel->isEnabled());
	QVERIFY(!inlineCancel->isHidden());
	QCOMPARE(tasks->taskCount(), 1);
	const QString taskId = tasks->taskIds().first();
	QVERIFY(tasks->task(taskId).cancelable);

	tasks->requestCancel(taskId);
	QTRY_VERIFY(!document.widget()->isBusy());
	QCOMPARE(tasks->taskCount(), 0);
	QVERIFY(send->isEnabled());
	QVERIFY(!cancel->isEnabled());
	QVERIFY(inlineCancel->isHidden());
	QCOMPARE(failedSpy.count(), 0);
	QCOMPARE(context->variable(QStringLiteral("error")).toString(),
		QStringLiteral("Запрос отменён"));

	// 2) Отмена кнопкой «✖» на ленте документа.
	send->mainButton()->click();
	QTRY_VERIFY(document.widget()->isBusy());
	QCOMPARE(tasks->taskCount(), 1);
	cancel->mainButton()->click();
	QTRY_VERIFY(!document.widget()->isBusy());
	QCOMPARE(tasks->taskCount(), 0);
	QVERIFY(send->isEnabled());
	QVERIFY(!cancel->isEnabled());
	QCOMPARE(failedSpy.count(), 0);

	// Без контекста (и без реестра задач) кнопка отмены остаётся рабочей и безопасной.
	FetchApiDocument standalone(&service);
	standalone.widget()->setLocation(QStringLiteral("http://127.0.0.1:%1/slow")
		.arg(server.serverPort()));
	standalone.widget()->sendRequest();
	QVERIFY(standalone.widget()->isBusy());
	standalone.widget()->cancelRequest();
	QTRY_VERIFY(!standalone.widget()->isBusy());
}

void TestFetchApi::globalFontSizeAppliesToDocumentEditors() {
	Resources resources;
	TestController controller(&resources);
	auto global = controller.globalContext();
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 15);

	FetchApiDocument document(nullptr);
	document.setContext(global->createDocumentContext(QStringLiteral("fetch-font")));
	QCOMPARE(document.widget()->requestEditorSettings().fontSize, 15);
	QCOMPARE(document.widget()->responseEditorSettings().fontSize, 15);

	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 19);
	QCOMPARE(document.widget()->requestEditorSettings().fontSize, 19);
	QCOMPARE(document.widget()->responseEditorSettings().fontSize, 19);

	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 0);
	const int systemSize = QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize();
	QCOMPARE(document.widget()->requestEditorSettings().fontSize, systemSize);
	QCOMPARE(document.widget()->responseEditorSettings().fontSize, systemSize);
}

void TestFetchApi::widgetParameterRoundTrip() {
	FetchApiWidget widget(nullptr);

	widget.setLocation(QStringLiteral("https://api.example.com/v1/items"));
	widget.setMethod(FetchApiMethod::Put);
	widget.setBodyText(QStringLiteral(R"({"name":"x"})"));
	widget.setParametersFormatted(QStringLiteral("page=2; size=10"));
	widget.setHeadersFormatted(QStringLiteral("X-Test: 1; Accept: application/json"));
	widget.setSslPolicy(FetchApiSslPolicy::TrustCustomCa);
	widget.setCaFile(QStringLiteral("C:/certs/ca.pem"));
	widget.setHandler(FetchApiHandlerType::Rest);

	QCOMPARE(widget.parametersFormatted(), QStringLiteral("page: 2\nsize: 10"));
	QCOMPARE(widget.headersFormatted(),
		QStringLiteral("Accept: application/json\nX-Test: 1"));

	const auto options = widget.requestOptions();
	QCOMPARE(options.location(), widget.location());
	QCOMPARE(options.method(), FetchApiMethod::Put);
	QCOMPARE(QString::fromUtf8(options.body()), QStringLiteral(R"({"name":"x"})"));
	QCOMPARE(valueOf(options.parameters(), QStringLiteral("page")), QStringLiteral("2"));
	QCOMPARE(valueOf(options.parameters(), QStringLiteral("size")), QStringLiteral("10"));
	QCOMPARE(valueOf(options.headers(), QStringLiteral("X-Test")), QStringLiteral("1"));
	QCOMPARE(options.sslPolicy(), FetchApiSslPolicy::TrustCustomCa);
	QCOMPARE(options.handler(), FetchApiHandlerType::Rest);
}

void TestFetchApi::widgetAuthentication() {
	FetchApiWidget widget(nullptr);
	widget.setLocation(QStringLiteral("https://example.com"));

	auto* authType = widget.findChild<QComboBox*>(QStringLiteral("FetchAuthTypeCombo"));
	auto* nameEdit = widget.findChild<QLineEdit*>(QStringLiteral("FetchAuthNameEdit"));
	auto* valueEdit = widget.findChild<QLineEdit*>(QStringLiteral("FetchAuthValueEdit"));
	QVERIFY(authType);
	QVERIFY(nameEdit);
	QVERIFY(valueEdit);

	// Basic: Authorization: Basic base64(логин:пароль)
	authType->setCurrentIndex(1);
	nameEdit->setText(QStringLiteral("user"));
	valueEdit->setText(QStringLiteral("secret"));

	auto options = widget.requestOptions();
	QCOMPARE(valueOf(options.headers(), QStringLiteral("Authorization")),
		QStringLiteral("Basic dXNlcjpzZWNyZXQ="));

	// Bearer: токен в поле имени.
	authType->setCurrentIndex(2);
	nameEdit->setText(QStringLiteral("token-123"));
	options = widget.requestOptions();
	QCOMPARE(valueOf(options.headers(), QStringLiteral("Authorization")),
		QStringLiteral("Bearer token-123"));

	// API key в query-параметр.
	authType->setCurrentIndex(3);
	nameEdit->setText(QStringLiteral("api_key"));
	valueEdit->setText(QStringLiteral("42"));
	auto* addTo = widget.findChild<QComboBox*>(QStringLiteral("FetchAuthAddToCombo"));
	QVERIFY(addTo);
	addTo->setCurrentIndex(1);
	options = widget.requestOptions();
	QCOMPARE(valueOf(options.parameters(), QStringLiteral("api_key")), QStringLiteral("42"));
	QVERIFY(options.headers().find(QStringLiteral("api_key")) == options.headers().end());
}

void TestFetchApi::widgetShowsResult() {
	FetchApiWidget widget(nullptr);

	FetchApiResult result;
	result.statusCode = 200;
	result.statusText = QStringLiteral("OK");
	result.data = QByteArray(R"({"a":1})");
	result.headers.append(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
	result.headers.append(QStringLiteral("Set-Cookie"),
		QStringLiteral("sid=abc; Path=/"));
	result.failed = false;
	result.elapsedMs = 5;
	result.size = result.data.size();

	widget.showResult(result);

	auto* status = widget.findChild<QLabel*>(QStringLiteral("FetchStatus"));
	auto* headers = widget.findChild<KeyValueEditorWidget*>(QStringLiteral("FetchResponseHeaders"));
	auto* cookies = widget.findChild<KeyValueEditorWidget*>(QStringLiteral("FetchResponseCookies"));
	QVERIFY(status);
	QVERIFY(headers);
	QVERIFY(cookies);
	QVERIFY(status->text().contains(QStringLiteral("200")));
	QCOMPARE(static_cast<int>(headers->parameters().size()), 2);
	QCOMPARE(static_cast<int>(cookies->parameters().size()), 1);
	QCOMPARE(cookies->parameters().at(0).name, QStringLiteral("sid"));

	widget.clearResult();
	QVERIFY(status->text().isEmpty());
	QCOMPARE(static_cast<int>(cookies->parameters().size()), 0);
}

void TestFetchApi::documentExposesSendProperties() {
	FetchApiDocument document(nullptr);
	QWidget host;
	const auto groups = document.createPropertyGroups(&host);

	// «Параметры отправки» — группа свойств кнопки «Отправить»; рядом —
	// параметры редакторов запроса и ответа.
	QCOMPARE(groups.size(), 3);
	const auto* requestGroup = findPropertyGroup(groups, QStringLiteral("request"));
	QVERIFY(requestGroup);
	QCOMPARE(requestGroup->title, QStringLiteral("Параметры отправки"));

	auto* properties = qobject_cast<PropertiesListWidget*>(requestGroup->editor);
	QVERIFY(properties);
	QVERIFY(!properties->isScrollable());
	QCOMPARE(properties->propertyCount(), 6);

	// Тип запроса: сейчас реализован только REST.
	auto* handler = qobject_cast<QComboBox*>(
		findPropertyEditor(properties, QStringLiteral("handler")));
	QVERIFY(handler);
	QCOMPARE(handler->count(), 1);
	QCOMPARE(handler->currentText(), QStringLiteral("REST"));

	// Параметры обработки TLS.
	auto* policy = qobject_cast<QComboBox*>(
		findPropertyEditor(properties, QStringLiteral("ssl-policy")));
	QVERIFY(policy);
	QCOMPARE(policy->count(), 3);
	QCOMPARE(policy->currentText(), QStringLiteral("Strict"));

	QVERIFY(findPropertyEditor(properties, QStringLiteral("ssl-ca-file")));

	// Тайм-ауты настраиваются отдельно: ответ ждём вплоть до бесконечности,
	// подключение ограничено своим значением.
	QVERIFY(findPropertyEditor(properties, QStringLiteral("timeout-ms")));
	QVERIFY(findPropertyEditor(properties, QStringLiteral("connection-timeout-ms")));
	QVERIFY(findPropertyEditor(properties, QStringLiteral("verbose")));
}

void TestFetchApi::documentRequestPropertiesChangeWidget() {
	FetchApiDocument document(nullptr);
	QWidget host;
	const auto groups = document.createPropertyGroups(&host);
	auto* properties = qobject_cast<PropertiesListWidget*>(groups.first().editor);
	QVERIFY(properties);
	QVERIFY(document.widget());

	auto* policy = qobject_cast<QComboBox*>(
		findPropertyEditor(properties, QStringLiteral("ssl-policy")));
	QVERIFY(policy);

	// Trust custom CA и Ignore errors меняют настройки виджета.
	policy->setCurrentIndex(1);
	QCOMPARE(document.widget()->sslPolicy(), FetchApiSslPolicy::TrustCustomCa);

	policy->setCurrentIndex(2);
	QCOMPARE(document.widget()->sslPolicy(), FetchApiSslPolicy::IgnoreErrors);
}

void TestFetchApi::documentRequestPropertiesWriteContext() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	FetchApiDocument document(nullptr);
	document.setContext(context);

	QWidget host;
	const auto groups = document.createPropertyGroups(&host);
	auto* properties = qobject_cast<PropertiesListWidget*>(groups.first().editor);
	QVERIFY(properties);

	auto* policy = qobject_cast<QComboBox*>(
		findPropertyEditor(properties, QStringLiteral("ssl-policy")));
	QVERIFY(policy);
	policy->setCurrentIndex(1);

	// Настройка сохраняется в контекст документа, как и параметры запроса.
	QCOMPARE(context->ownVariables().value(QStringLiteral("ssl-policy")).toString(),
		QStringLiteral("trust-custom-ca"));
	QCOMPARE(document.variable(QStringLiteral("ssl-policy")).toString(),
		QStringLiteral("trust-custom-ca"));
}

void TestFetchApi::documentHeadersBidirectional() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	FetchApiDocument document(nullptr);
	document.setContext(context);
	QVERIFY(document.widget());

	// Контекст → поля документа: `headers` — такой же параметр запроса,
	// как body/params.
	context->setVariable(QStringLiteral("headers"),
		QStringLiteral("X-Test: 1"));
	QCOMPARE(document.widget()->headersFormatted(), QStringLiteral("X-Test: 1"));

	// Поля документа → контекст: правка заголовков пользователем сразу
	// попадает в переменную (edited → requestEdited → writeRequestToContext).
	auto* headersEditor = document.widget()->findChild<KeyValueEditorWidget*>(
		QStringLiteral("FetchRequestHeaders"));
	QVERIFY(headersEditor);
	auto* table = headersEditor->findChild<QTableWidget*>();
	QVERIFY(table);
	QVERIFY(table->rowCount() >= 1);
	table->item(0, 0)->setText(QStringLiteral("X-Other"));
	table->item(0, 1)->setText(QStringLiteral("2"));
	QCOMPARE(context->variable(QStringLiteral("headers")).toString(),
		QStringLiteral("X-Other: 2"));

	// Так же для тела запроса.
	document.widget()->setBodyText(QStringLiteral("{\"a\":1}"));
	QCOMPARE(context->variable(QStringLiteral("body")).toString(),
		QStringLiteral("{\"a\":1}"));
}

void TestFetchApi::metadataContainsHeaders() {
	FetchApiDocumentMetadata metadata;
	QStringList names;
	for (const auto& variable : metadata.variables()) {
		names << variable.name;
	}

	QVERIFY(names.contains(QStringLiteral("headers")));
	QVERIFY(names.contains(QStringLiteral("body")));
	QVERIFY(names.contains(QStringLiteral("title")));
	QVERIFY(names.contains(QStringLiteral("method")));
	QVERIFY(names.contains(QStringLiteral("params")));
	QVERIFY(names.contains(QStringLiteral("ssl-policy")));
	QVERIFY(names.contains(QStringLiteral("ssl-ca-file")));
	QVERIFY(names.contains(QStringLiteral("handler")));
	QVERIFY(names.contains(QStringLiteral("timeout-ms")));
	QVERIFY(names.contains(QStringLiteral("connection-timeout-ms")));
	QVERIFY(names.contains(QStringLiteral("verbose")));
	// `location` — вычисляемый собранный адрес: документ находится и по нему.
	QVERIFY(names.contains(QStringLiteral("location")));

	// Каждая переменная восстановления объявлена в метаданных: иначе
	// двунаправленная связь документа не применяла бы её при привязке.
	for (const auto& name : metadata.restoreVariables()) {
		QVERIFY2(names.contains(name), qPrintable(name));
	}
}

void TestFetchApi::metadataRestoreVariables() {
	FetchApiDocumentMetadata metadata;
	const auto names = metadata.restoreVariables();

	// Набор восстановления — параметры запроса, включая введённый адрес
	// (`title`), query-параметры (`params`) и тело (`body`).
	const QStringList expected = {
		QStringLiteral("title"),
		QStringLiteral("method"),
		QStringLiteral("headers"),
		QStringLiteral("params"),
		QStringLiteral("body-mode"),
		QStringLiteral("body"),
		QStringLiteral("body-form"),
		QStringLiteral("body-multipart"),
		QStringLiteral("timeout-ms"),
		QStringLiteral("connection-timeout-ms"),
		QStringLiteral("ssl-policy"),
		QStringLiteral("verbose"),
		QStringLiteral("handler"),
	};
	QCOMPARE(names, expected);

	// `location` — вычисляемый документом адрес (собирается из `title` и
	// `params`); результат ответа и путь CA автоматически не восстанавливаются.
	QVERIFY(!names.contains(QStringLiteral("location")));
	QVERIFY(!names.contains(QStringLiteral("ssl-ca-file")));
	QVERIFY(!names.contains(QStringLiteral("data")));
	QVERIFY(!names.contains(QStringLiteral("response-headers")));
	QVERIFY(!names.contains(QStringLiteral("status-code")));
}

void TestFetchApi::keyValuesTextFormat() {
	KeyValueEditorWidget editor;

	std::vector<KeyValueEditorWidget::Parameter> parameters;
	parameters.push_back({ QStringLiteral("webparameter"), QStringLiteral("webvalue"),
		QString(), true });
	parameters.push_back({ QStringLiteral("webarray[0].webvalue"),
		QStringLiteral("value"), QString(), true });
	parameters.push_back({ QStringLiteral("disabled"), QStringLiteral("no"),
		QStringLiteral("выключен"), false });
	editor.setParameters(parameters);

	// Текстовый вид — text-editor с форматом `имя: значение`; имена с
	// индексами массива и точками допустимы.
	auto* convert = editor.findChild<QToolButton*>(QStringLiteral("KeyValueConvert"));
	QVERIFY(convert);
	convert->click();

	auto* textEditor = editor.findChild<PagedTextEditor*>(
		QStringLiteral("KeyValueTextEditor"));
	QVERIFY(textEditor);
	const auto text = textEditor->text();
	QVERIFY2(text.contains(QStringLiteral("webparameter: webvalue")), qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("webarray[0].webvalue: value")),
		qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("// disabled: no <p>выключен</p>")),
		qPrintable(text));

	// В текстовом виде «+» дописывает строку формата, а не открывает диалог.
	auto* add = editor.findChild<QToolButton*>(QStringLiteral("KeyValueAdd"));
	QVERIFY(add);
	const auto linesBefore = textEditor->text().count(QLatin1Char('\n'));
	add->click();
	QCOMPARE(textEditor->text().count(QLatin1Char('\n')), linesBefore + 1);
	QVERIFY(textEditor->setText(textEditor->text()
		+ QStringLiteral("\nadded: 3")));

	// Правка текстового режима видна сразу, без перехода в таблицу: запрос
	// должен отправляться с актуальными парами.
	QCOMPARE(static_cast<int>(editor.parameters().size()), 4);
	QCOMPARE(editor.parameters().at(3).name, QStringLiteral("added"));

	// Пустые строки в текстовом режиме не превращаются в пустые параметры.
	QVERIFY(textEditor->setText(textEditor->text() + QStringLiteral("\n\n   \n")));

	// Обратный перевод сохраняет пары и выключенность.
	convert->click();
	auto* table = editor.findChild<QTableWidget*>();
	QVERIFY(table);
	QCOMPARE(table->rowCount(), 4);
	const auto restored = editor.parameters();
	QCOMPARE(static_cast<int>(restored.size()), 4);
	QCOMPARE(restored.at(1).name, QStringLiteral("webarray[0].webvalue"));
	QCOMPARE(restored.at(1).value, QStringLiteral("value"));
	QCOMPARE(restored.at(2).isEnabled, false);
	QCOMPARE(restored.at(2).description, QStringLiteral("выключен"));
	QCOMPARE(restored.at(3).name, QStringLiteral("added"));
	QCOMPARE(restored.at(3).value, QStringLiteral("3"));
}

void TestFetchApi::headerDialogUsesStandardSet() {
	// Без базы диалог показывает стандартный набор из кода.
	FetchHeaderDialog dialog(nullptr);
	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("FetchHeaderList"));
	QVERIFY(list);
	QVERIFY(list->count() >= 15);
	QVERIFY(dialog.selectedHeaders().isEmpty());

	list->item(0)->setCheckState(Qt::Checked);
	const auto selected = dialog.selectedHeaders();
	QCOMPARE(static_cast<int>(selected.size()), 1);
	QCOMPARE(selected.first().name, QStringLiteral("Accept"));

	// Свой заголовок добавляется в список и отмечается.
	auto* nameEdit = dialog.findChild<QLineEdit*>(QStringLiteral("FetchHeaderName"));
	auto* valueEdit = dialog.findChild<QLineEdit*>(QStringLiteral("FetchHeaderValue"));
	auto* save = dialog.findChild<QPushButton*>(QStringLiteral("FetchHeaderSave"));
	QVERIFY(nameEdit);
	QVERIFY(valueEdit);
	QVERIFY(save);
	nameEdit->setText(QStringLiteral("X-Custom-Test"));
	valueEdit->setText(QStringLiteral("42"));
	save->click();

	bool found = false;
	for (int row = 0; row < list->count(); row++) {
		if (list->item(row)->text().startsWith(QStringLiteral("X-Custom-Test:"))) {
			found = true;
			QCOMPARE(list->item(row)->checkState(), Qt::Checked);
		}
	}
	QVERIFY(found);
}

void TestFetchApi::headersServiceFallsBackToStandardSet() {
	FetchApiHeadersService service(nullptr);
	const auto headers = service.headers();
	QVERIFY(headers.size() >= 15);
	QVERIFY(!service.save(FetchApiHeader{ QStringLiteral("X-Test"),
		QStringLiteral("1"), QString(), false }));
	QVERIFY(!service.lastError().isEmpty());
}

void TestFetchApi::headersServiceReadsAndWritesDatabase() {
	FetchApiDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));

	FetchApiHeadersService service(database.service());

	// Миграция сеет стандартный набор: он приходит из таблицы headers.
	auto headers = service.headers();
	QVERIFY(headers.size() >= 15);
	bool acceptIsBuiltin = false;
	for (const auto& header : headers) {
		if (header.name == QStringLiteral("Accept")) {
			acceptIsBuiltin = header.builtin;
		}
	}
	QVERIFY(acceptIsBuiltin);

	// Пользовательский заголовок сохраняется в базу и читается обратно.
	QString error;
	QVERIFY2(service.save({ QStringLiteral("X-Custom-Test"), QStringLiteral("1"),
		QStringLiteral("свой заголовок"), false }, &error), qPrintable(error));

	headers = service.headers();
	bool customFound = false;
	for (const auto& header : headers) {
		if (header.name != QStringLiteral("X-Custom-Test")) {
			continue;
		}

		customFound = true;
		QCOMPARE(header.value, QStringLiteral("1"));
		QCOMPARE(header.description, QStringLiteral("свой заголовок"));
		QVERIFY(!header.builtin);
	}
	QVERIFY(customFound);

	// Повторное сохранение обновляет значение, а не дублирует запись.
	QVERIFY(service.save({ QStringLiteral("X-Custom-Test"), QStringLiteral("2"),
		QString(), false }));
	headers = service.headers();
	int customCount = 0;
	for (const auto& header : headers) {
		if (header.name == QStringLiteral("X-Custom-Test")) {
			customCount++;
			QCOMPARE(header.value, QStringLiteral("2"));
		}
	}
	QCOMPARE(customCount, 1);

	// Диалог показывает справочник из базы: сохранённый заголовок виден и
	// отмечен по запросу пользователя.
	FetchHeaderDialog dialog(&service);
	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("FetchHeaderList"));
	QVERIFY(list);
	bool listed = false;
	for (int row = 0; row < list->count(); row++) {
		if (list->item(row)->text().startsWith(QStringLiteral("X-Custom-Test:"))) {
			listed = true;
			QVERIFY(list->item(row)->text().contains(QStringLiteral("2")));
		}
	}
	QVERIFY(listed);
	list->item(0)->setCheckState(Qt::Checked);
	QCOMPARE(dialog.selectedHeaders().size(), 1);
}

void TestFetchApi::documentTitleIsAddressAndLocationIsAssembledUrl() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	FetchApiDocument document(nullptr);
	document.setContext(context);

	// После привязки контекста видны все имена документа, а не только
	// переданные при создании: `title`, `location` и второе имя адреса ответа.
	const auto contextNames = context->variableNames();
	QVERIFY(contextNames.contains(QStringLiteral("title")));
	QVERIFY(contextNames.contains(QStringLiteral("location")));
	QVERIFY(contextNames.contains(QStringLiteral("url")));
	QVERIFY(contextNames.contains(QStringLiteral("response-url")));

	// Введённый адрес — стандартная переменная `title` (имя вкладки),
	// собранный адрес запроса — `location` (подсказка вкладки).
	document.widget()->setLocation(QStringLiteral("https://api.example.com/items"));
	QCOMPARE(context->variable(QStringLiteral("title")).toString(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(document.tabToolTip(), QStringLiteral("https://api.example.com/items"));

	// Ответ с другим адресом не меняет введённый адрес: адрес ответа лежит в
	// response-url.
	FetchApiResult result;
	result.location = QStringLiteral("https://api.example.com/items");
	result.url = QUrl(QStringLiteral("https://cdn.example.com/redirected?page=2"));
	result.statusCode = 200;
	result.failed = false;
	result.applyToContext(*context);

	QCOMPARE(document.widget()->location(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(context->variable(QStringLiteral("title")).toString(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(context->variable(QStringLiteral("response-url")).toString(),
		QStringLiteral("https://cdn.example.com/redirected?page=2"));

	// Параметр запроса: строка адреса (`title`) не меняется, а собранный
	// адрес (`location`) получает query. Правка параметров — как у
	// пользователя: через ячейку таблицы.
	auto* paramsEditor = document.widget()->findChild<KeyValueEditorWidget*>(
		QStringLiteral("FetchRequestParams"));
	QVERIFY(paramsEditor);
	auto* table = paramsEditor->findChild<QTableWidget*>();
	QVERIFY(table);
	if (table->rowCount() == 0) {
		paramsEditor->findChild<QToolButton*>(QStringLiteral("KeyValueAdd"))->click();
	}
	table->item(0, 0)->setText(QStringLiteral("page"));
	table->item(0, 1)->setText(QStringLiteral("2"));

	const auto request = context->variable(QStringLiteral("request")).toString();
	QVERIFY2(request.contains(QStringLiteral("page=2")), qPrintable(request));
	QCOMPARE(context->variable(QStringLiteral("title")).toString(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		QStringLiteral("https://api.example.com/items?page=2"));
	QCOMPARE(document.tabToolTip(),
		QStringLiteral("https://api.example.com/items?page=2"));
}

void TestFetchApi::documentRestoresTitleAndBody() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	// Состояние, сохранённое в узле SystemRouter: title и body входят в
	// набор восстановления.
	context->setVariable(QStringLiteral("title"),
		QStringLiteral("https://api.example.com/items"));
	context->setVariable(QStringLiteral("method"), QStringLiteral("POST"));
	context->setVariable(QStringLiteral("body"), QStringLiteral(R"({"a":1})"));
	context->setVariable(QStringLiteral("headers"), QStringLiteral("X-Test: 1"));

	FetchApiDocument document(nullptr);
	document.setContext(context);

	QCOMPARE(document.widget()->location(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(document.widget()->method(), FetchApiMethod::Post);
	QCOMPARE(document.widget()->bodyText(), QStringLiteral(R"({"a":1})"));
	QCOMPARE(document.widget()->headersFormatted(), QStringLiteral("X-Test: 1"));

	// location — вычисляемый адрес с query-параметрами, а не сохранённый
	// ввод; после привязки контекста он собирается из title и params.
	QCOMPARE(context->variable(QStringLiteral("title")).toString(),
		QStringLiteral("https://api.example.com/items"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		QStringLiteral("https://api.example.com/items"));
}

void TestFetchApi::documentRestoresParams() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	const QString baseUrl = QStringLiteral("https://api.example.com/items");
	const QString redirectValue = QStringLiteral("https://example.com/cb?a=1&b=2");
	context->setVariable(QStringLiteral("title"), baseUrl);
	context->setVariable(QStringLiteral("params"),
		QStringLiteral("redirect: ") + redirectValue + QStringLiteral("\npage: 2"));

	FetchApiDocument document(nullptr);
	document.setContext(context);

	QCOMPARE(document.widget()->location(), baseUrl);
	const auto params = FetchApiFormat::parseKeyValues(document.widget()->parametersFormatted());
	QCOMPARE(static_cast<int>(params.size()), 2);
	QCOMPARE(valueOf(params, QStringLiteral("page")), QStringLiteral("2"));
	QCOMPARE(valueOf(params, QStringLiteral("redirect")), redirectValue);

	// Собранный адрес в контексте совпадает с фактическим URL с query.
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		document.widget()->requestUrl());
	QVERIFY(document.widget()->requestUrl().contains(QStringLiteral("page=2")));

	// Внешнее изменение `params` обновляет редактор и пересобирает `location`.
	context->setVariable(QStringLiteral("params"), QStringLiteral("size=20"));
	QCOMPARE(document.widget()->parametersFormatted(), QStringLiteral("size: 20"));
	QCOMPARE(context->variable(QStringLiteral("params")).toString(), QStringLiteral("size: 20"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		document.widget()->requestUrl());
	QVERIFY(!context->variable(QStringLiteral("location")).toString()
		.contains(QStringLiteral("page=")));

	// Изменение адреса через `title` пересчитывает собранный адрес с `params`.
	context->setVariable(QStringLiteral("title"), QStringLiteral("https://api.example.com/v2"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		document.widget()->requestUrl());
	QVERIFY(context->variable(QStringLiteral("location")).toString()
		.contains(QStringLiteral("size=20")));

	// Алиас `query` тоже восстанавливает параметры, если `params` не задан.
	auto aliasContext = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("alias"));
	aliasContext->setVariable(QStringLiteral("title"), baseUrl);
	aliasContext->setVariable(QStringLiteral("query"), QStringLiteral("q=test"));

	FetchApiDocument aliasDoc(nullptr);
	aliasDoc.setContext(aliasContext);
	QCOMPARE(aliasDoc.widget()->parametersFormatted(), QStringLiteral("q: test"));
	QCOMPARE(aliasContext->variable(QStringLiteral("params")).toString(), QStringLiteral("q: test"));
}

void TestFetchApi::documentWritesTitleAndBody() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	FetchApiDocument document(nullptr);
	document.setContext(context);

	// UI → контекст: введённый адрес пишется в `title`, тело — в `body`,
	// собранный адрес — в вычисляемый `location`.
	document.widget()->setLocation(QStringLiteral("https://api.example.com/v1"));
	document.widget()->setBodyText(QStringLiteral("payload"));

	QCOMPARE(context->variable(QStringLiteral("title")).toString(),
		QStringLiteral("https://api.example.com/v1"));
	QCOMPARE(context->variable(QStringLiteral("body")).toString(),
		QStringLiteral("payload"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		QStringLiteral("https://api.example.com/v1"));
}

void TestFetchApi::documentEditorPropertyGroups() {
	auto global = makeGlobalContext();
	// Параметры обычного text-editor: их же применяет FetchApi.
	global->setVariable(QStringLiteral("documents.text.wordwrap"), true);
	global->setVariable(QStringLiteral("documents.text.font.size"), 14);
	global->setVariable(QStringLiteral("documents.text.tab.spaces"), 4);

	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	FetchApiDocument document(nullptr);
	document.setContext(context);
	QVERIFY(document.widget());

	auto* body = document.widget()->findChild<PagedTextEditor*>(
		QStringLiteral("FetchBodyEdit"));
	auto* response = document.widget()->findChild<PagedTextEditor*>(
		QStringLiteral("FetchResponseBody"));
	auto* headers = document.widget()->findChild<KeyValueEditorWidget*>(
		QStringLiteral("FetchRequestHeaders"));
	auto* params = document.widget()->findChild<KeyValueEditorWidget*>(
		QStringLiteral("FetchRequestParams"));
	QVERIFY(body);
	QVERIFY(response);
	QVERIFY(headers);
	QVERIFY(params);

	// Параметры `documents.text.*` применены к редакторам запроса и ответа.
	// Оба редактора — PagedTextEditor с одинаковым набором параметров.
	QCOMPARE(body->wordWrap(), true);
	QCOMPARE(body->fontSize(), 14);
	QCOMPARE(body->tabWidth(), 4);
	QCOMPARE(body->lineNumbersVisible(), false);

	QCOMPARE(response->wordWrap(), true);
	QCOMPARE(response->fontSize(), 14);
	QCOMPARE(response->tabWidth(), 4);
	QCOMPARE(response->lineNumbersVisible(), false);

	for (auto* editor : { headers, params }) {
		auto* text = editor->findChild<PagedTextEditor*>(
			QStringLiteral("KeyValueTextEditor"));
		QVERIFY(text);
		QCOMPARE(text->wordWrap(), true);
		QCOMPARE(text->fontSize(), 14);
		QCOMPARE(text->tabWidth(), 4);
	}

	// В свойствах — отдельная группа на каждый редактор; группы свёрнуты.
	QWidget host;
	const auto groups = document.createPropertyGroups(&host);
	QCOMPARE(groups.size(), 3);

	const auto* requestEditor = findPropertyGroup(groups,
		QStringLiteral("request-editor"));
	const auto* responseEditor = findPropertyGroup(groups,
		QStringLiteral("response-editor"));
	QVERIFY(requestEditor);
	QVERIFY(responseEditor);
	QCOMPARE(requestEditor->title, QStringLiteral("Параметры редактора запроса"));
	QCOMPARE(responseEditor->title, QStringLiteral("Параметры редактора ответа"));
	QVERIFY(!requestEditor->expanded);
	QVERIFY(!responseEditor->expanded);

	auto* requestProperties = qobject_cast<PropertiesListWidget*>(
		requestEditor->editor);
	auto* responseProperties = qobject_cast<PropertiesListWidget*>(
		responseEditor->editor);
	QVERIFY(requestProperties);
	QVERIFY(responseProperties);
	QCOMPARE(requestProperties->propertyCount(), 5);
	QCOMPARE(responseProperties->propertyCount(), 5);

	// У обоих редакторов одинаковый набор: размер шрифта, перенос строк,
	// номера строк, язык подсветки и сворачивание блоков. Ширины табуляции
	// в свойствах нет — это глобальная настройка documents.text.tab.spaces.
	auto* requestWrap = findPropertyCheckBox(requestProperties,
		QStringLiteral("request-wordwrap"));
	QVERIFY(requestWrap);
	QCOMPARE(requestWrap->isChecked(), true);
	auto* requestFont = qobject_cast<QSpinBox*>(findPropertyEditor(requestProperties,
		QStringLiteral("request-font-size")));
	QVERIFY(requestFont);
	QCOMPARE(requestFont->value(), 14);
	QVERIFY(!findPropertyEditor(requestProperties,
		QStringLiteral("request-tab-width")));
	QVERIFY(findPropertyCheckBox(requestProperties,
		QStringLiteral("request-line-numbers")));
	QVERIFY(findPropertyEditor(requestProperties,
		QStringLiteral("request-language")));
	auto* requestFolding = findPropertyCheckBox(requestProperties,
		QStringLiteral("request-folding"));
	QVERIFY(requestFolding);

	auto* responseLineNumbers = findPropertyCheckBox(responseProperties,
		QStringLiteral("response-line-numbers"));
	QVERIFY(responseLineNumbers);
	QCOMPARE(responseLineNumbers->isChecked(), false);

	// Изменения в свойствах сразу применяются к своему редактору.
	requestWrap->setChecked(false);
	QCOMPARE(body->wordWrap(), false);
	for (auto* editor : { headers, params }) {
		auto* text = editor->findChild<PagedTextEditor*>(
			QStringLiteral("KeyValueTextEditor"));
		QVERIFY(text);
		QCOMPARE(text->wordWrap(), false);
	}

	requestFolding->setChecked(true);
	QCOMPARE(body->isFoldingEnabled(), true);

	responseLineNumbers->setChecked(true);
	QCOMPARE(response->lineNumbersVisible(), true);

	auto* responseFont = qobject_cast<QSpinBox*>(findPropertyEditor(responseProperties,
		QStringLiteral("response-font-size")));
	QVERIFY(responseFont);
	responseFont->setValue(18);
	QCOMPARE(response->fontSize(), 18);
}

void TestFetchApi::documentPropertiesFieldSurvivesEditorRebuild() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global,
		QStringLiteral("doc"));
	FetchApiDocument document(nullptr);
	document.setContext(context);

	QWidget host;
	QWidget* first = document.createPropertiesEditor(&host);
	QVERIFY(first);
	QVERIFY(first->findChild<QWidget*>(
		QStringLiteral("FetchRequestLocation")) != nullptr);

	// Панель свойств пересоздаёт редактор, удаляя поле запроса. Обработчик
	// requestEdited не должен обращаться к удалённому указателю.
	delete first;
	document.widget()->setBodyText(QStringLiteral("{\"after\":true}"));
	QCOMPARE(document.widget()->bodyText(), QStringLiteral("{\"after\":true}"));
}

void TestFetchApi::documentEditorSettingsInContext() {
	auto global = makeGlobalContext();
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	FetchApiDocument document(nullptr);
	document.setContext(context);
	QVERIFY(document.widget());

	// Параметры обоих редакторов хранятся в переменных контекста: их можно
	// скопировать в порождаемый документ и получить готовые значения.
	const QStringList names = {
		QStringLiteral("request-editor.font-size"),
		QStringLiteral("request-editor.word-wrap"),
		QStringLiteral("request-editor.line-numbers"),
		QStringLiteral("request-editor.folding"),
		QStringLiteral("request-editor.language"),
		QStringLiteral("response-editor.font-size"),
		QStringLiteral("response-editor.word-wrap"),
		QStringLiteral("response-editor.line-numbers"),
		QStringLiteral("response-editor.folding"),
		QStringLiteral("response-editor.language"),
	};
	for (const auto& name : names) {
		QVERIFY2(context->hasVariable(name), qPrintable(name));
	}

	auto* body = document.widget()->findChild<PagedTextEditor*>(
		QStringLiteral("FetchBodyEdit"));
	QVERIFY(body);
	QCOMPARE(context->variable(QStringLiteral("request-editor.font-size")).toInt(),
		body->fontSize());

	// Изменение переменной извне применяется к редактору.
	context->setVariable(QStringLiteral("request-editor.font-size"), 20);
	QCOMPARE(body->fontSize(), 20);
	context->setVariable(QStringLiteral("request-editor.word-wrap"), true);
	QCOMPARE(body->wordWrap(), true);
	context->setVariable(QStringLiteral("request-editor.line-numbers"), true);
	QCOMPARE(body->lineNumbersVisible(), true);
}

void TestFetchApi::documentRibbonExpandedByDefault() {
	FetchApiDocument document(nullptr);

	auto* ribbon = document.findChild<DocumentRibbon*>();
	QVERIFY(ribbon);
	// Лента по умолчанию развёрнута: кнопка «Отправить» видна сразу.
	QVERIFY(!ribbon->isCollapsed());

	// Переключатель сворачивает и снова разворачивает ленту.
	ribbon->setCollapsed(true);
	QVERIFY(ribbon->isCollapsed());
	ribbon->setCollapsed(false);
	QVERIFY(!ribbon->isCollapsed());
}

void TestFetchApi::documentRibbonSendsRequest() {
	FetchApiDocument document(nullptr);
	QVERIFY(document.widget());

	auto* send = findRibbonButton(&document, QStringLiteral("📨"));
	QVERIFY(send);
	QCOMPARE(send->propertiesGroup(), QStringLiteral("request"));
	QVERIFY(send->propertiesButton());

	// Без HTTP-сервиса отправка сообщает об ошибке; кнопка ленты остаётся
	// точкой запуска и при свёрнутой по умолчанию ленте.
	QSignalSpy failed(document.widget(), &FetchApiWidget::requestFailed);
	send->mainButton()->click();
	QCOMPARE(failed.count(), 1);

	QSignalSpy requested(send, &RibbonButton::propertiesRequested);
	send->propertiesButton()->click();
	QCOMPARE(requested.count(), 1);
	QCOMPARE(requested.first().at(0).toString(), QStringLiteral("request"));
}

void TestFetchApi::widgetShowsResponseInTextEditor() {
	FetchApiWidget widget(nullptr);

	// Ответ — text-editor, а не простое текстовое поле.
	auto* body = widget.findChild<PagedTextEditor*>(QStringLiteral("FetchResponseBody"));
	QVERIFY(body);
	QVERIFY(body->isReadOnly());
	QCOMPARE(QString::fromLatin1(body->metaObject()->className()),
		QStringLiteral("PagedTextEditor"));

	FetchApiResult result;
	result.statusCode = 200;
	result.statusText = QStringLiteral("OK");
	result.data = QByteArray("plain response");
	result.headers.append(QStringLiteral("Content-Type"), QStringLiteral("text/plain"));
	result.failed = false;

	widget.showResult(result);
	QCOMPARE(body->text(), QStringLiteral("plain response"));

	// Кодировка берётся из charset заголовка Content-Type.
	FetchApiResult encoded;
	encoded.statusCode = 200;
	encoded.headers.append(QStringLiteral("Content-Type"),
		QStringLiteral("text/plain; charset=utf-16le"));
	const auto text = QStringLiteral("hello");
	encoded.data.reserve(static_cast<qsizetype>(text.size() * 2));
	encoded.data.append(reinterpret_cast<const char*>(text.utf16()),
		static_cast<qsizetype>(text.size() * 2));
	encoded.failed = false;

	widget.showResult(encoded);
	QCOMPARE(body->text(), text);
}

namespace {

class ExternalEditorServices : public ServicesRegistry {
public:
	template<typename T>
	void put(std::unique_ptr<T> service) {
		registerService<T>(std::move(service));
	}
};

class ExternalEditorController : public DocumentsUiController {
public:
	ExternalEditorController(Resources* resources, ServicesRegistry* services)
		: DocumentsUiController(resources), _services(services) {
	}

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return _services;
	}

private:
	void initContext() override {
	}

	ServicesRegistry* _services;
};

/// Модальный `NewDocumentDialog` подтверждается с выбранным `xtype`: таймер
/// повторяется, пока диалог не откроется на event loop `exec()`.
void acceptDialogWithType(const QString& xtype, int attempt = 0) {
	QTimer::singleShot(0, [xtype, attempt] {
		auto* dialog = qobject_cast<NewDocumentDialog*>(
			QApplication::activeModalWidget());
		if (!dialog) {
			if (attempt < 50) {
				acceptDialogWithType(xtype, attempt + 1);
			}
			return;
		}

		auto* list = dialog->findChild<QListWidget*>(
			QStringLiteral("NewDocumentDialogTypes"));
		if (list) {
			for (int i = 0; i < list->count(); ++i) {
				list->setCurrentRow(i);
				if (dialog->documentType() == xtype) {
					break;
				}
			}
		}
		dialog->accept();
	});
}

struct ExternalEditorFixture {
	TestLanguageDatabase database;
	Resources resources;
	std::unique_ptr<ExternalEditorServices> services;
	std::unique_ptr<ExternalEditorController> controller;
	std::unique_ptr<MainWindow> window;

	ExternalEditorFixture() {
		resources.Directories.set(QStringLiteral("path.theme"),
			QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR "/assets/themes/dark")));

		auto languages = std::make_unique<LanguageService>(&resources);
		languages->setDefinitionProvider(std::make_unique<LanguageDbProvider>(
			database.databasesService()));
		languagesPtr = languages.get();
		services = std::make_unique<ExternalEditorServices>();
		services->put<LanguageService>(std::move(languages));
		services->put<FormatterPluginManager>(
			std::make_unique<FormatterPluginManager>(&resources));

		controller = std::make_unique<ExternalEditorController>(
			&resources, services.get());
		window = std::make_unique<MainWindow>(controller->globalContext(), nullptr, false);
		auto* registry = controller->widgets();
		registry->registerFactory({ "Content.FetchApi.FetchApi", "fetch-api", false,
			QStringLiteral("Fetch") },
			[](const QString&, const WidgetBuildHandler& h) -> QWidget* {
				return new FetchApiDocument(nullptr, h.parent);
			});
		registry->registerFactory({ "Content.TextEditor.PagedText", "text-editor", false,
			QStringLiteral("Текстовый редактор") },
			[this](const QString&, const WidgetBuildHandler& h) -> QWidget* {
				return new PagedTextDocument(languagesPtr,
					services->get<FormatterPluginManager>(), h.parent);
			});
	}

	FetchApiDocument* createFetchDocument(const QString& id,
		const QVariantMap& variables = {}) {
		auto* registry = controller->widgets();
		auto* widget = window->createWidget(id, MainWindow::WidgetKind::Document,
			QStringLiteral("Fetch"), QString(), [registry] {
				WidgetBuildHandler buildHandler;
				return registry->build(QStringLiteral("fetch-api"), buildHandler);
			}, QString(), QStringLiteral("fetch-api"), nullptr, variables);
		return qobject_cast<FetchApiDocument*>(widget);
	}

	PagedTextDocument* onlyTextEditorDocument(QString* id = nullptr) const {
		PagedTextDocument* found = nullptr;
		for (const auto& docId : window->widgetIds(MainWindow::WidgetKind::Document)) {
			if (auto* doc = qobject_cast<PagedTextDocument*>(
				window->document(docId))) {
				found = doc;
				if (id) {
					*id = docId;
				}
			}
		}
		return found;
	}

private:
	LanguageService* languagesPtr = nullptr;
};

} // namespace

void TestFetchApi::externalRequestBodyEditorKeepsLanguageBufferAndSave() {
	ExternalEditorFixture fixture;
	QVERIFY2(fixture.database.isValid(), qPrintable(fixture.database.error()));

	QVariantMap fetchVariables;
	fetchVariables.insert(QStringLiteral("request-editor.font-size"), 15);
	fetchVariables.insert(QStringLiteral("request-editor.word-wrap"), true);
	fetchVariables.insert(QStringLiteral("request-editor.line-numbers"), true);
	fetchVariables.insert(QStringLiteral("request-editor.folding"), false);
	fetchVariables.insert(QStringLiteral("request-editor.language"), QString());
	auto* fetchDoc = fixture.createFetchDocument(QStringLiteral("fetch"), fetchVariables);
	QVERIFY(fetchDoc);
	auto* apiWidget = fetchDoc->findChild<FetchApiWidget*>();
	QVERIFY(apiWidget);
	const QString initialBody = QStringLiteral("{\"key\": \"value\"}");
	apiWidget->setBodyMode(FetchApiBodyMode::Json);
	apiWidget->setBodyText(initialBody);
	QCOMPARE(apiWidget->requestHighlightLanguage(), QStringLiteral("json"));

	acceptDialogWithType(QStringLiteral("text-editor"));
	auto* editButton = fetchDoc->findChild<QToolButton*>(
		QStringLiteral("FetchEditRequestBody"));
	QVERIFY(editButton);
	editButton->click();

	QString editorId;
	auto* bodyDoc = fixture.onlyTextEditorDocument(&editorId);
	QVERIFY2(bodyDoc != nullptr, "внешний text-editor не создан");
	const auto editorContext = bodyDoc->context();
	QVERIFY(editorContext);
	QCOMPARE(editorContext->owningDocumentContext(), fetchDoc->context());
	QVERIFY(editorContext->hasVariable(QStringLiteral("language")));
	QCOMPARE(editorContext->variable(QStringLiteral("language")).toString(),
		QStringLiteral("json"));
	QVERIFY(bodyDoc->editor()->highlightingLanguage() != nullptr);
	QCOMPARE(bodyDoc->editor()->highlightingLanguage()->info.id,
		QStringLiteral("json"));
	QCOMPARE(bodyDoc->editor()->fontSize(), 15);
	QVERIFY(bodyDoc->editor()->wordWrap());
	QVERIFY(bodyDoc->editor()->lineNumbersVisible());

	const auto fetchBuffer = fetchDoc->context()->buffer(QStringLiteral("data"));
	QVERIFY(fetchBuffer != nullptr);
	QCOMPARE(editorContext->buffer(QStringLiteral("data")), fetchBuffer);
	QVERIFY(bodyDoc->editor()->hasAttachedBuffer());
	QVERIFY(bodyDoc->editor()->hasBufferWriteAccess());
	QCOMPARE(bodyDoc->editor()->text(), initialBody);

	QSignalSpy saveSpy(editorContext.get(), &CommandContext::eventFired);
	bodyDoc->editor()->setCursorPosition(0, 0);
	QVERIFY(bodyDoc->editor()->insertText(QStringLiteral("\n")));
	QVERIFY(bodyDoc->isModified());
	QVERIFY(bodyDoc->save());

	QCOMPARE(bodyDoc->editor()->text(), QStringLiteral("\n") + initialBody);
	QCOMPARE(apiWidget->bodyText(), bodyDoc->editor()->text());
	QCOMPARE(fetchBuffer->text(), bodyDoc->editor()->text());
	QVERIFY(!bodyDoc->isModified());
	bool saveEventSeen = false;
	for (const auto& call : saveSpy) {
		if (call.at(0).toString() == CommandContext::documentSaveCompleteEvent()) {
			saveEventSeen = true;
		}
	}
	QVERIFY(saveEventSeen);

	// После сохранения тело запроса подставляется обратно во встроенный редактор.
	QCOMPARE(fixture.window->documentContext(editorId)->variable(
		QStringLiteral("language")).toString(), QStringLiteral("json"));
}

void TestFetchApi::externalResponseCopyKeepsContentTypeLanguage() {
	ExternalEditorFixture fixture;
	QVERIFY2(fixture.database.isValid(), qPrintable(fixture.database.error()));

	auto* fetchDoc = fixture.createFetchDocument(QStringLiteral("fetch-copy"));
	QVERIFY(fetchDoc);
	auto* apiWidget = fetchDoc->findChild<FetchApiWidget*>();
	QVERIFY(apiWidget);

	FetchApiResult result;
	result.statusCode = 200;
	result.failed = false;
	result.headers.append(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
	result.data = QByteArrayLiteral("{\"answer\": 42}");
	apiWidget->showResult(result);
	QCOMPARE(apiWidget->responseHighlightLanguage(), QStringLiteral("json"));
	const QString responseText = apiWidget->responseBodyText();
	QVERIFY(responseText.contains(QStringLiteral("\"answer\": 42")));

	acceptDialogWithType(QStringLiteral("text-editor"));
	auto* copyButton = fetchDoc->findChild<QToolButton*>(
		QStringLiteral("FetchCopyResponseToDocument"));
	QVERIFY(copyButton);
	copyButton->click();

	auto* bodyDoc = fixture.onlyTextEditorDocument();
	QVERIFY2(bodyDoc != nullptr, "документ копии ответа не создан");
	const auto editorContext = bodyDoc->context();
	QVERIFY(editorContext);
	QCOMPARE(editorContext->variable(QStringLiteral("language")).toString(),
		QStringLiteral("json"));
	QVERIFY(bodyDoc->editor()->highlightingLanguage() != nullptr);
	QCOMPARE(bodyDoc->editor()->highlightingLanguage()->info.id,
		QStringLiteral("json"));
	QCOMPARE(bodyDoc->editor()->text(), responseText);

	// Копия независима: общего буфера с fetch-api нет, сохранение пишет в `data`.
	QVERIFY(!bodyDoc->editor()->hasAttachedBuffer());
	bodyDoc->editor()->setCursorPosition(0, 0);
	QVERIFY(bodyDoc->editor()->insertText(QStringLiteral("\n")));
	QVERIFY(bodyDoc->save());
	QCOMPARE(editorContext->variable(QStringLiteral("data")).toString(),
		QStringLiteral("\n") + responseText);
	QCOMPARE(apiWidget->responseBodyText(), responseText);
}

QTEST_MAIN(TestFetchApi)
#include "test_fetch_api.moc"
