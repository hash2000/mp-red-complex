#include "Content/UsersModule/commands/users_cmd.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Content/ConsoleModule/widgets/console/console_image.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/models/user_view.h"
#include "Libs/Identity/identity.h"

class UsersCommand::Private {
public:
	Private(UsersCommand* parent) : q(parent) { }
	UsersCommand* q;

	void printUser(ConsoleTable& table, const std::shared_ptr<UserView> user);
	void printUsersFullInfo(std::shared_ptr<CommandContext> context, const std::list<std::shared_ptr<UserView>>& users);
	bool login(std::shared_ptr<CommandContext> context, const QString& username, const QString& password);
	bool logout(std::shared_ptr<CommandContext> context);
	bool registerUser(std::shared_ptr<CommandContext> context, const QString& username, const QString& password);
	bool restoreAccount(std::shared_ptr<CommandContext> context, const QString& seed, const QString& password, const QString& username);
	bool showIdentity(std::shared_ptr<CommandContext> context);
};


UsersCommand::UsersCommand(QObject* parent)
	: d(std::make_unique<Private>(this))
	, ICommand(parent)
{
}

UsersCommand::~UsersCommand() = default;

QString UsersCommand::help() const {
	return R"(users action=<command>[, param=<value>]
	logout
	login username=<login>, password=<password>
	register username=<login>, password=<password>
	restore seed="<list of seed phrase, all words are separated by a space>", username=<login>, password=<new password>
	identity
	)";
}

void UsersCommand::Private::printUser(ConsoleTable& table, const std::shared_ptr<UserView> user) {
	QString permissions;
	for (auto it = user->permissions.begin(); it != user->permissions.end(); it++) {
		if (it != user->permissions.begin()) {
			permissions += "<br/>";
		}
		permissions += *it;
	}

	table.addRow({
		user->data->icon,
		user->data->loginHash,
		user->data->displayName,
		user->data->createdAt.toString("yyyy-MM-dd HH:mm:ss"),
		permissions
		});
}

void UsersCommand::Private::printUsersFullInfo(std::shared_ptr<CommandContext> context, const std::list<std::shared_ptr<UserView>>& users) {
	const auto controller = context->commandController();

	ConsoleTable table({ "..", "Id", "Name", "Created", "Permissions" });
	for (const auto user : users) {
		printUser(table, user);
	}

	printConsole(controller, table);
}

bool UsersCommand::Private::login(std::shared_ptr<CommandContext> context, const QString& username, const QString& password) {
	const auto controller = context->commandController();
	const auto services = controller->services();
	auto usersService = services->get<UsersService>();

	auto loginResult = usersService->login(username, password);
	if (!loginResult) {
		controller->printError("User login failed");
		return false;
	}

	controller->printSuccess("User login");
	return true;
}

bool UsersCommand::Private::logout(std::shared_ptr<CommandContext> context) {
	const auto controller = context->commandController();
	const auto services = controller->services();
	auto usersService = services->get<UsersService>();

	if (!usersService->isAuthenticated()) {
		controller->printError("User is not authorized");
		return false;
	}

	usersService->logout();
	controller->printSuccess("User logout");
	return true;
}

bool UsersCommand::Private::registerUser(std::shared_ptr<CommandContext> context, const QString& username, const QString& password) {
	const auto controller = context->commandController();
	const auto services = controller->services();
	auto registryService = services->get<UsersRegistryService>();

	QStringList seedPhrase;
	if (!registryService->registerUser(username, password, seedPhrase)) {
		controller->printError(QString("Can't register user %1")
			.arg(username));
		return false;
	}

	controller->printSuccess(QString("User registered. %1. Seed phrase: [%2]")
		.arg(username)
		.arg(seedPhrase.join(" ")));
	return true;
}

bool UsersCommand::Private::restoreAccount(std::shared_ptr<CommandContext> context,
	const QString& seed, const QString& password, const QString& username) {
	const auto controller = context->commandController();
	const auto services = controller->services();
	auto registryService = services->get<UsersRegistryService>();

	const auto wordList = seed.split(" ", Qt::SkipEmptyParts);
	if (wordList.size() != 12 && wordList.size() != 24) {
		controller->printError("Seed phrase must contain 12 or 24 words.");
		return false;
	}

	if (username.trimmed().isEmpty()) {
		controller->printError("Username is required to restore an account on this machine.");
		return false;
	}

	if (!registryService->restoreFromSeed(wordList, password, username)) {
		controller->printError("User restore failed.");
		return false;
	}

	controller->printSuccess("User restored. Sign in with the username and new password.");
	return true;
}

bool UsersCommand::Private::showIdentity(std::shared_ptr<CommandContext> context) {
	const auto controller = context->commandController();
	const auto services = controller->services();
	auto usersService = services->get<UsersService>();

	if (!usersService->hasIdentity()) {
		controller->printError("User is not authorized.");
		return false;
	}

	const auto card = usersService->identityCard();
	if (!card) {
		controller->printError("Identity is not available.");
		return false;
	}

	ConsoleTable table({ "Field", "Value" });
	table.addRow({ "User hash", card->userHash });
	table.addRow({ "Peer id", Identity::peerId(card->signPublicKey) });
	table.addRow({ "Sign key", QString::fromLatin1(card->signPublicKey.toBase64()) });
	table.addRow({ "Box key", QString::fromLatin1(card->boxPublicKey.toBase64()) });
	table.addRow({ "Identity JSON", usersService->publicIdentityJson() });

	printConsole(controller, table);
	return true;
}

bool UsersCommand::execute(std::shared_ptr<CommandContext> context) {
	const auto controller = context->commandController();
	const auto action = context->variable("action").toString();
	if (action.isEmpty()) {
		controller->printError(QString("Usage: %1").arg(help()));
		return false;
	}

	if (action == "login") {
		return d->login(context,
			context->variable("username").toString(),
			context->variable("password").toString());
	}
	else if (action == "logout") {
		return d->logout(context);
	}
	else if (action == "register") {
		return d->registerUser(context,
			context->variable("username").toString(),
			context->variable("password").toString());
	}
	else if (action == "restore") {
		return d->restoreAccount(context,
			context->variable("seed").toString(),
			context->variable("password").toString(),
			context->variable("username").toString());
	}
	else if (action == "identity") {
		return d->showIdentity(context);
	}

	return true;
}
