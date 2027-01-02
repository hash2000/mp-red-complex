#include "Content/FetchApiModule/commands/fetch_api_cmd.h"
#include "Content/FetchApiModule/models/fetch_opt.h"
#include "Content/FetchApiModule/services/fetch_service.h"

#include "Libs/Base/background_task_registry.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"

#include <QJsonDocument>
#include <QMap>
#include <QPointer>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QUuid>

namespace {

const char* kShowSslAction = "show-ssl";
const char* kSendAction = "send";
const char* kShowEditorVariable = "show-editor";

} // namespace

class FetchApiCommand::Private {
public:
	Private(FetchApiCommand* parent) : q(parent) { }
	FetchApiCommand* q;

	bool sendRequest(const std::shared_ptr<CommandContext>& context,
		const FetchApiOpt& options, bool showEditor);
	bool showSsl(const std::shared_ptr<CommandContext>& context);

	/// Контекст, в который пишется результат: документ, вызвавший команду,
	/// либо глобальный контекст, чтобы значения были видны всем командам
	/// и документам.
	static std::shared_ptr<CommandContext> resultContext(
		const std::shared_ptr<CommandContext>& context);

	/// Тело запроса из переменной контекста: JSON-блок, байты или текст.
	static QByteArray bodyFromVariable(const QVariant& value);

	/// Открыть тело ответа в text-editor (отдельный документ).
	static bool openResponseInEditor(const std::shared_ptr<CommandContext>& context,
		const FetchApiResult& result);

	/// Таблица «Status | Content-Type | Size | Time» для консоли.
	static ConsoleTable resultTable(const FetchApiResult& result);
};

FetchApiCommand::FetchApiCommand(QObject* parent)
	: ICommand(parent)
	, d(std::make_unique<Private>(this)) {
}

FetchApiCommand::~FetchApiCommand() = default;

QString FetchApiCommand::help() const {
	return QStringLiteral(
		"fetch-api action=send, location=<url>\n"
		"    [, method=get|post|put|delete|patch|head]\n"
		"    [, params=\"a=1; b=2\"]        query-параметры\n"
		"    [, headers=\"Name: value; Name2: value2\"]\n"
		"    [, body-mode=none|json|urlencoded|multipart]\n"
		"    [, body=<<json>>{\"x\":1}<</json>>]          JSON-тело\n"
		"    [, body-form=\"a=1; b=2\"]                  x-www-form-urlencoded\n"
		"    [, body-multipart=\"a=1; b=2\"]             multipart/form-data\n"
		"    [, ssl-policy=strict|trust-custom-ca|ignore-errors]\n"
		"    [, ssl-ca-file=<path>][, handler=rest][, show-editor=true]\n"
		"    [, timeout-ms=<мс>][, connection-timeout-ms=<мс>]\n"
		"        0 — ждать бесконечно; без параметра — значение из настроек\n"
		"    [, verbose=true]\n"
		"fetch-api action=show-ssl\n"
		"fetch-api action=get, location=<url>   — метод прямо в action\n"
		"Результат пишется в контекст: data, content-type, response-headers,\n"
		"status-code, status-text, error, error-code, elapsed-ms, size,\n"
		"response-url (и устаревший url).\n"
		"Собранный запрос (метод, URL с query, заголовки, тело) — в переменной\n"
		"request; location не меняется.\n"
		"Событие контекста по завершении: fetch-api.complete.");
}

std::shared_ptr<CommandContext> FetchApiCommand::Private::resultContext(
	const std::shared_ptr<CommandContext>& context) {
	if (!context) {
		return nullptr;
	}

	if (auto document = context->owningDocumentContext()) {
		return document;
	}

	return context->globalContext();
}

QByteArray FetchApiCommand::Private::bodyFromVariable(const QVariant& value) {
	if (!value.isValid()) {
		return {};
	}

	if (value.metaType() == QMetaType::fromType<QJsonDocument>()) {
		return value.toJsonDocument().toJson(QJsonDocument::Compact);
	}

	if (value.metaType() == QMetaType::fromType<QByteArray>()) {
		return value.toByteArray();
	}

	return value.toString().toUtf8();
}

ConsoleTable FetchApiCommand::Private::resultTable(const FetchApiResult& result) {
	ConsoleTable table({ QStringLiteral("Status"), QStringLiteral("Content-Type"),
		QStringLiteral("Size"), QStringLiteral("Time") });

	const auto status = result.statusCode > 0
		? QStringLiteral("%1 %2").arg(result.statusCode).arg(result.statusText).trimmed()
		: QStringLiteral("—");
	const auto contentType = result.contentType().isEmpty()
		? QStringLiteral("—") : result.contentType();

	table.addRow({
		status,
		contentType,
		QStringLiteral("%1 B").arg(result.size),
		QStringLiteral("%1 ms").arg(result.elapsedMs)
		});

	return table;
}

bool FetchApiCommand::Private::openResponseInEditor(
	const std::shared_ptr<CommandContext>& context, const FetchApiResult& result) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}

	// Документ создаётся штатной командой зоны: text-editor получает `data`
	// и работает в режиме данных (файл не требуется).
	const QString documentId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	const QMap<QString, QString> arguments = {
		{ QStringLiteral("action"), QStringLiteral("create") },
		{ QStringLiteral("target"), QStringLiteral("text-editor") },
		{ QStringLiteral("id"), documentId },
		{ QStringLiteral("title"), QStringLiteral("fetch-api %1").arg(result.statusCode) },
		{ QStringLiteral("data"), result.text() },
	};

	if (!controller->executeCommand(QStringLiteral("documents"), arguments)) {
		return false;
	}

	// Исходные байты тела сохраняем в контекст документа: редактор сможет
	// переоткрыть данные в любой кодировке без сохранения в файл.
	if (auto* ui = DocumentsUiController::from(controller)) {
		if (auto* window = ui->mainWindow()) {
			if (auto documentContext = window->documentContext(documentId)) {
				documentContext->setVariable(QStringLiteral("data-bytes"), result.data);
			}
		}
	}

	return true;
}

bool FetchApiCommand::Private::sendRequest(const std::shared_ptr<CommandContext>& context,
	const FetchApiOpt& options, bool showEditor) {
	auto* controller = context->commandController();
	auto* services = controller->services();
	auto* service = services ? services->get<FetchApiService>() : nullptr;
	if (!service) {
		controller->printError(QStringLiteral(
			"fetch-api: сервис выполнения запросов недоступен"));
		return false;
	}

	const auto target = Private::resultContext(context);
	const auto description = options.describe();

	// Собранный запрос — отдельная переменная контекста результата:
	// location остаётся введённым адресом, а query-параметры видны здесь.
	if (target) {
		target->setVariable(FetchApiVariables::kRequest, options.requestJson());
	}

	if (options.verbose()) {
		controller->print(QStringLiteral("fetch-api: запрос\n%1")
			.arg(options.describeRequest()));
	}

	// Контроллер может быть уничтожен раньше, чем придёт ответ; контекст
	// результата держим shared_ptr — он переживёт документ.
	QPointer<CommandController> guard(controller);
	QPointer<BackgroundTaskRegistry> tasks(controller->backgroundTasks());
	const QString taskId = QStringLiteral("fetch-api.cmd.%1")
		.arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
	QString requestId;
	const bool started = service->execute(options,
		[guard, tasks, taskId, target, showEditor, description](const FetchApiResult& result) {
			if (tasks) {
				tasks->endTask(taskId);
			}

			if (target) {
				result.applyToContext(*target);
			}

			if (!guard) {
				return;
			}

			if (result.cancelled) {
				guard->printWarning(QStringLiteral("fetch-api: %1 — запрос отменён")
					.arg(description));
				return;
			}

			if (result.failed) {
				guard->printError(QStringLiteral("fetch-api: %1. %2")
					.arg(description, result.errorMessage()));
			}
			else {
				guard->printSuccess(QStringLiteral("fetch-api: %1").arg(description));
			}

			printConsole(guard, Private::resultTable(result));

			if (!showEditor) {
				return;
			}

			if (result.data.isEmpty()) {
				guard->printWarning(QStringLiteral(
					"fetch-api: тело ответа пусто, редактор не открыт"));
				return;
			}

			if (!Private::openResponseInEditor(target, result)) {
				guard->printError(QStringLiteral(
					"fetch-api: не удалось открыть ответ в редакторе"));
			}
		},
		nullptr, &requestId);

	if (!started) {
		controller->printError(QStringLiteral("fetch-api: %1").arg(service->lastError()));
		return false;
	}

	if (tasks) {
		tasks->beginTask(taskId, QStringLiteral("fetch-api: %1").arg(description),
			false, true);
		tasks->setTaskProgress(taskId, -1);
		QPointer<FetchApiService> serviceGuard(service);
		connect(tasks, &BackgroundTaskRegistry::taskCancelRequested, service,
			[tasks, serviceGuard, taskId, requestId](const QString& id) {
				if (id == taskId && serviceGuard) {
					serviceGuard->cancelRequest(requestId);
				}
			});
	}

	controller->print(QStringLiteral("fetch-api: запрос отправлен — %1").arg(description));
	return true;
}

bool FetchApiCommand::Private::showSsl(const std::shared_ptr<CommandContext>& context) {
	auto* controller = context->commandController();

	ConsoleTable table({ QStringLiteral("Option"), QStringLiteral("Value") });
	table.addRow({ QStringLiteral("SSL support"),
		QSslSocket::supportsSsl() ? QStringLiteral("yes") : QStringLiteral("no") });
	table.addRow({ QStringLiteral("Backend"), QSslSocket::activeBackend() });
	table.addRow({ QStringLiteral("OpenSSL build"), QSslSocket::sslLibraryBuildVersionString() });
	table.addRow({ QStringLiteral("OpenSSL runtime"), QSslSocket::sslLibraryVersionString() });
	table.addRow({ QStringLiteral("System CA certificates"),
		QString::number(QSslConfiguration::defaultConfiguration().caCertificates().size()) });
	table.addRow({ QStringLiteral("Policies"),
		QStringLiteral("strict, trust-custom-ca, ignore-errors") });

	printConsole(controller, table);
	return true;
}

bool FetchApiCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	auto* controller = context->commandController();
	const auto action = context->variable(QStringLiteral("action"))
		.toString().trimmed().toLower();
	if (action.isEmpty()) {
		controller->printError(QStringLiteral("Использование:\n%1").arg(help()));
		return false;
	}

	if (action == QLatin1String(kShowSslAction)) {
		return d->showSsl(context);
	}

	// action — либо действие send, либо сам HTTP-метод (сокращённая запись).
	auto methodText = context->variable(QString::fromLatin1(FetchApiVariables::kMethod))
		.toString().trimmed();
	if (action != QLatin1String(kSendAction)) {
		const auto parsed = From<FetchApiMethod>::from(action);
		if (!parsed) {
			controller->printError(QStringLiteral("fetch-api: неизвестное действие «%1»\n%2")
				.arg(action, help()));
			return false;
		}

		if (methodText.isEmpty()) {
			methodText = action;
		}
	}

	if (methodText.isEmpty()) {
		methodText = QStringLiteral("get");
	}

	FetchApiOpt options;

	// Адрес строки ввода — стандартная переменная `title`; `location` —
	// собранный адрес с параметрами, поэтому он используется только если
	// адреса ввода нет (документ создан с одним `location`).
	auto location = context->variable(
		QString::fromLatin1(FetchApiVariables::kTitle)).toString().trimmed();
	if (location.isEmpty()) {
		location = context->variable(
			QString::fromLatin1(FetchApiVariables::kLocation)).toString().trimmed();
	}
	options.setLocation(location);

	if (!options.setMethod(methodText)) {
		controller->printError(QStringLiteral("fetch-api: неизвестный HTTP-метод «%1»")
			.arg(methodText));
		return false;
	}

	const auto handlerText = context->variable(QString::fromLatin1(FetchApiVariables::kHandler))
		.toString();
	if (!options.setHandler(handlerText)) {
		controller->printError(QStringLiteral(
			"fetch-api: обработчик «%1» не поддерживается").arg(handlerText));
		return false;
	}

	auto params = context->variable(QString::fromLatin1(FetchApiVariables::kParams)).toString();
	if (params.isEmpty()) {
		params = context->variable(QString::fromLatin1(FetchApiVariables::kParamsAlias)).toString();
	}
	options.setParametersFormatted(params);
	options.setHeadersFormatted(context->variable(
		QString::fromLatin1(FetchApiVariables::kHeaders)).toString());

	// Content-Type можно задать отдельной переменной — это удобно для JSON-тела.
	const auto contentType = context->variable(
		QString::fromLatin1(FetchApiVariables::kContentType)).toString();
	if (!contentType.isEmpty() && !options.hasHeader(QStringLiteral("Content-Type"))) {
		options.addHeader(QStringLiteral("Content-Type"), contentType);
	}

	// Режим тела и данные всех режимов: переменные независимы, переключение
	// режима не стирает остальные.
	const auto bodyModeText = context->variable(
		QString::fromLatin1(FetchApiVariables::kBodyMode)).toString();
	const auto bodyMode = From<FetchApiBodyMode>::from(bodyModeText);
	options.setBodyMode(bodyMode.value_or(FetchApiBodyMode::Json));
	options.setBody(Private::bodyFromVariable(context->variable(
		QString::fromLatin1(FetchApiVariables::kBody))));
	options.setFormParametersFormatted(context->variable(
		QString::fromLatin1(FetchApiVariables::kBodyForm)).toString());
	options.setMultipartParametersFormatted(context->variable(
		QString::fromLatin1(FetchApiVariables::kBodyMultipart)).toString());

	const auto sslPolicyText = context->variable(
		QString::fromLatin1(FetchApiVariables::kSslPolicy)).toString();
	if (!options.setSslPolicy(sslPolicyText)) {
		controller->printError(QStringLiteral("fetch-api: неизвестная политика TLS «%1»")
			.arg(sslPolicyText));
		return false;
	}

	const auto caFile = context->variable(
		QString::fromLatin1(FetchApiVariables::kSslCaFile)).toString();
	if (!caFile.isEmpty()) {
		QString error;
		if (!options.loadCustomCaFromFile(caFile, &error)) {
			controller->printError(QStringLiteral("fetch-api: %1").arg(error));
			return false;
		}
	}

	const auto showEditorText = context->variable(QString::fromLatin1(kShowEditorVariable))
		.toString().trimmed().toLower();
	const bool showEditor = showEditorText == QStringLiteral("true")
		|| showEditorText == QStringLiteral("1")
		|| showEditorText == QStringLiteral("yes");

	// Тайм-ауты и подробный лог: 0 — бесконечно, отсутствие значения —
	// умолчание сервиса (-1).
	const auto timeoutVariable = context->variable(
		QString::fromLatin1(FetchApiVariables::kTimeoutMs));
	if (timeoutVariable.isValid() && !timeoutVariable.toString().trimmed().isEmpty()) {
		options.setTimeoutMs(timeoutVariable.toInt());
	}

	const auto connectionTimeoutVariable = context->variable(
		QString::fromLatin1(FetchApiVariables::kConnectionTimeoutMs));
	if (connectionTimeoutVariable.isValid()
		&& !connectionTimeoutVariable.toString().trimmed().isEmpty()) {
		options.setConnectionTimeoutMs(connectionTimeoutVariable.toInt());
	}

	const auto verboseText = context->variable(
		QString::fromLatin1(FetchApiVariables::kVerbose)).toString().trimmed().toLower();
	options.setVerbose(verboseText == QStringLiteral("true")
		|| verboseText == QStringLiteral("1")
		|| verboseText == QStringLiteral("yes"));

	if (!options.isValid()) {
		controller->printError(location.isEmpty()
			? QStringLiteral("fetch-api: не задан адрес запроса (location)")
			: QStringLiteral("fetch-api: некорректный адрес запроса: %1").arg(location));
		return false;
	}

	return d->sendRequest(context, options, showEditor);
}
