#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Base/background_task_registry.h"
#include "Libs/Engine/scripting/i_command.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/documents_active_context.h"
#include "Libs/Engine/scripting/system_options/system_options_registry.h"
#include "Libs/Engine/scripting/system_options/system_option.h"
#include "Libs/Engine/scripting/system_options/system_options_store.h"
#include "Libs/Engine/console/console_table.h"
#include "Libs/Engine/console/console_json.h"
#include "Libs/Resources/resources.h"

#include <QDebug>
#include <QPointer>
#include <QScopedValueRollback>
#include <QThread>
#include <QTimer>
#include <QUuid>

namespace {
/// Период фоновой очистки мёртвых контекстов по умолчанию.
constexpr int kDefaultCleanupIntervalMs = 30000;
}

class CommandController::Private {
public:
	std::shared_ptr<CommandContext> globalContext;
	/// Корневой контекст документов `.documents`; владеется контроллером,
	/// иначе он уничтожался бы вместе с локальной ссылкой.
	std::shared_ptr<CommandContext> documentsContext;
	/// Корневой контекст системных настроек `.options`.
	std::shared_ptr<CommandContext> optionsContext;
	std::unique_ptr<SystemOptionsRegistry> systemOptions;
	/// Идёт возврат системного параметра в границы: не сохраняем промежуточное.
	bool clampingSystemOption = false;
	/// Идёт загрузка параметров профиля: variableChanged рассылается слушателям,
	/// но автосохранение в options.yaml не выполняется.
	bool loadingSystemOptions = false;
	/// Фоновые задачи приложения: один реестр на контроллер.
	std::unique_ptr<BackgroundTaskRegistry> backgroundTasks;
	Resources* resources;

	/// Фоновый поток периодической очистки мёртвых контекстов.
	QThread* cleanupThread = nullptr;

	std::shared_ptr<CommandContext> createLocalContext();
	int cleanupIntervalMs() const;
};

CommandController::CommandController(Resources* resources, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {

	d->resources = resources;
	d->globalContext = std::make_shared<CommandContext>(this, std::shared_ptr<CommandContext>() /*is global context*/, "");
	d->systemOptions = std::make_unique<SystemOptionsRegistry>();
	d->backgroundTasks = std::make_unique<BackgroundTaskRegistry>();
}

CommandController::~CommandController() {
	stopContextCleanup();
	d->documentsContext.reset();
	d->optionsContext.reset();
	d->globalContext.reset();
}

int CommandController::Private::cleanupIntervalMs() const {
	int interval = kDefaultCleanupIntervalMs;
	if (resources) {
		interval = resources->Variables.get(
			"command.context.cleanupIntervalMs", interval).toInt();
	}

	return interval > 0 ? interval : kDefaultCleanupIntervalMs;
}

void CommandController::startContextCleanup() {
	if (d->cleanupThread) {
		return;
	}

	d->cleanupThread = new QThread(this);
	d->cleanupThread->setObjectName(QStringLiteral("CommandContextCleanup"));

	// Таймер живёт в фоновом потоке, а очистка выполняется в потоке
	// контроллера: реестр контекстов принадлежит GUI-потоку.
	auto* timer = new QTimer();
	timer->setInterval(d->cleanupIntervalMs());
	timer->moveToThread(d->cleanupThread);
	qDebug() << "CommandController: context cleanup interval" << timer->interval() << "ms";

	QObject::connect(d->cleanupThread, &QThread::started, timer, [timer]() {
		timer->start();
	});
	QObject::connect(timer, &QTimer::timeout, this, [this]() {
		pruneDeadContexts();
	}, Qt::QueuedConnection);
	QObject::connect(d->cleanupThread, &QThread::finished, timer, &QObject::deleteLater);

	d->cleanupThread->start();
}

void CommandController::stopContextCleanup() {
	if (!d->cleanupThread) {
		return;
	}

	d->cleanupThread->quit();
	if (!d->cleanupThread->wait(2000)) {
		qWarning() << "CommandController: context cleanup thread did not stop in time";
	}

	d->cleanupThread = nullptr;
}

int CommandController::pruneDeadContexts() {
	if (!d->globalContext) {
		return 0;
	}

	return d->globalContext->pruneDeadContexts();
}

void CommandController::init() {
	initSystemContexts();

	initContext();

	// Фоновый поток периодически убирает контексты, владельцы которых
	// уже уничтожены.
	startContextCleanup();

	const auto controller = d->globalContext->commandController();
	controller->printSuccess(QString("CommandController initialized with %1 available commands")
		.arg(commandProcessor()->availableCommands().size()));
}

void CommandController::initSystemContexts() {
	if (!d->globalContext) {
		return;
	}

	// Системные параметры — переменные глобального контекста. Документы
	// не должны менять их сами по себе, поэтому контекст `.documents`
	// открывается только для чтения, а документы работают в режиме Lazy:
	// запись создаёт их собственные переменные.
	d->documentsContext = d->globalContext->documentsContext();
	d->documentsContext->setVariablesMode(CommandContext::VariablesMode::ReadOnly);

	// Привилегированный контекст системных настроек: документ с ролью
	// DocumentRule::SystemOptions работает в нём в режиме Mutable.
	d->optionsContext = d->globalContext->optionsContext();

	// Контекст активного документа публикуется в глобальной переменной
	// `documents.active.context` (поле `namespace`): её обновляет MainWindow,
	// когда пользователь выбирает документ в центральной области.
	if (!d->globalContext->hasVariable(DocumentsActiveContext::variableName())) {
		DocumentsActiveContext::set(d->globalContext, QString());
	}

	// Значения по умолчанию записываются в глобальный контекст, поэтому
	// настройки существуют независимо от того, открыт ли их документ.
	if (d->systemOptions) {
		const int applied = d->systemOptions->applyDefaults(*d->globalContext);
		if (applied > 0) {
			qDebug() << "CommandController: applied" << applied << "system option defaults";
		}

		// Пользовательские значения профиля перекрывают значения по умолчанию.
		if (d->resources) {
			SystemOptionsStore::load(*d->resources, *d->systemOptions,
				*d->globalContext);
		}

		// Любое изменение системного параметра (из UI или консоли) сразу
		// сохраняется в options.yaml профиля.
		connect(d->globalContext.get(), &CommandContext::variableChanged, this,
			[this](const QString&, const QString& name, const QVariant&,
				const QVariant& newValue) {
				if (!d->systemOptions || d->loadingSystemOptions) {
					return;
				}
				const auto option = d->systemOptions->option(name);
				if (!option) {
					return;
				}

				// Значение вне границ возвращаем к ближайшему допустимому:
				// у системного параметра Integer это единственный барьер
				// для записи из консоли и скриптов.
				if (option->type == SystemOptionType::Integer) {
					const int requested = newValue.toInt();
					const int clamped = option->clampInt(requested);
					if (clamped != requested) {
						qWarning() << "System option" << name << "value" << requested
							<< "is out of range, clamped to" << clamped;
						if (!d->clampingSystemOption) {
							d->clampingSystemOption = true;
							d->globalContext->setVariable(name, clamped);
							d->clampingSystemOption = false;
						}
						return;
					}
				}

				if (!d->resources) {
					return;
				}
				SystemOptionsStore::save(*d->resources, *d->systemOptions,
					*d->globalContext);
			});

		if (d->resources) {
			QPointer<CommandController> guard(this);
			d->resources->setProfileChangedCallback(
				[guard](const QString&) {
					if (guard) {
						guard->reloadSystemOptions();
					}
				});
		}
	}
}

void CommandController::reloadSystemOptions() {
	if (!d->globalContext || !d->systemOptions || !d->resources) {
		return;
	}

	// Состояние включения сети — решение текущей сессии: сохранённое в файле
	// collab.enabled=true не должно само поднимать сеть при входе в профиль.
	const QStringList runtimeOnlyOptions = {
		QString::fromLatin1(SystemOptions::kCollabEnabled)
	};

	QScopedValueRollback<bool> loadingGuard(d->loadingSystemOptions, true);
	for (const auto& option : d->systemOptions->options()) {
		if (runtimeOnlyOptions.contains(option.name)) {
			continue;
		}
		d->globalContext->setVariable(option.name, option.defaultValue);
	}
	SystemOptionsStore::load(*d->resources, *d->systemOptions,
		*d->globalContext, runtimeOnlyOptions);
}

SystemOptionsRegistry* CommandController::systemOptions() const {
	return d->systemOptions.get();
}

BackgroundTaskRegistry* CommandController::backgroundTasks() const {
	return d->backgroundTasks.get();
}

Resources* CommandController::resources() const {
	return d->resources;
}

std::shared_ptr<CommandContext> CommandController::globalContext() {
	return d->globalContext;
}

std::shared_ptr<CommandContext> CommandController::documentsContext() {
	if (!d->globalContext) {
		return nullptr;
	}

	if (!d->documentsContext) {
		d->documentsContext = d->globalContext->documentsContext();
	}

	return d->documentsContext;
}

bool CommandController::execute(const QString& commandText, QObject* requester) {
	return commandProcessor()->execute(commandText, d->createLocalContext());
}

bool CommandController::executeCommand(const QString& commandName, const QMap<QString, QString>& args, QObject* requester) {
	return commandProcessor()->executeCommand(commandName, args, d->createLocalContext());
}

std::shared_ptr<CommandContext> CommandController::Private::createLocalContext() {
	auto nsLocal = QUuid::createUuid().toString(QUuid::WithoutBraces)
		.remove('-');
	return globalContext->createScopedContext(nsLocal);
}

void CommandController::print(const QString& message, const QString& styleClass, const QString& type) {
	QMetaObject::invokeMethod(this, [this, message, styleClass, type]() {
		emit outputRequested(message, styleClass, type);
	}, Qt::QueuedConnection);
}

void CommandController::print(const ConsoleTable& table, const QString& styleClass) {
	const auto html = table.toHtml();
	if (html.isEmpty()) {
		return;
	}

	print(html, styleClass, kCommandPrintStyle_Table);
}

void CommandController::print(const ConsoleJson& json, const QString& styleClass) {
	const auto html = json.toHtml();
	if (html.isEmpty()) {
		return;
	}

	print(html, styleClass, kCommandPrintStyle_Json);
}

void CommandController::printSystem(const QString& message) {
	print(message, "system");
}

void CommandController::printError(const QString& message) {
	print(message, "error");
}

void CommandController::printSuccess(const QString& message) {
	print(message, "success");
}

void CommandController::printWarning(const QString& message) {
	print(message, "warning");
}
