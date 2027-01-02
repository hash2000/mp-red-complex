#pragma once
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Resources/resources.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <memory>
#include <vector>

/// Контроллер без команд и сервисов: нужен только глобальный контекст
/// с описанием типа базы `highlighting`.
class TestLanguageController final : public CommandController {
public:
	explicit TestLanguageController(Resources* resources)
		: CommandController(resources) {
	}

	~TestLanguageController() override = default;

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

/// Временная база `highlighting` с миграциями из эталонной конфигурации.
///
/// Все тесты подсветки получают правила только из базы: YAML-файлов с
/// правилами в конфигурации больше нет. Класс создаёт временный профиль,
/// применяет все миграции `text_chunks` и подключает `LanguageDbProvider` к
/// `LanguageService`.
class TestLanguageDatabase {
public:
	TestLanguageDatabase() {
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
		resources.Directories.set(QStringLiteral("path.theme"),
			QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR "/assets/themes/dark")));
		resources.Directories.set(QStringLiteral("path.configurations"),
			QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)));
		if (!resources.selectProfile(QStringLiteral("default"))) {
			errorText = QStringLiteral("Не удалось выбрать временный профиль");
			return;
		}

		controller = std::make_unique<TestLanguageController>(&resources);
		auto databaseContext = controller->globalContext()->createScopedContext(
			QStringLiteral("database"));
		auto typesContext = databaseContext->createScopedContext(QStringLiteral("types"));
		auto textChunksContext = typesContext->createScopedContext(
			QStringLiteral("text_chunks"));
		contexts.push_back(databaseContext);
		contexts.push_back(typesContext);
		contexts.push_back(textChunksContext);

		const auto rootPath = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR);
		const auto readMigration = [&rootPath](const QString& name) {
			QFile file(rootPath
				+ QStringLiteral("/database_types/migrations/text_chunks/") + name);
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
		addMigration(20261201120000LL, QStringLiteral("Initialize highlighting database"),
			readMigration(QStringLiteral("20261201120000-up-Initialize-highlighting.sql")),
			readMigration(QStringLiteral("20261201120000-down.sql")));
		addMigration(20261202090000LL, QStringLiteral("Add popular languages"),
			readMigration(QStringLiteral("20261202090000-up-Add-popular-languages.sql")),
			readMigration(QStringLiteral("20261202090000-down.sql")));
		addMigration(20261203120000LL, QStringLiteral("Add JavaScript and TypeScript"),
			readMigration(QStringLiteral("20261203120000-up-Add-javascript-typescript.sql")),
			readMigration(QStringLiteral("20261203120000-down.sql")));
		addMigration(20261208120000LL, QStringLiteral("Add fold modes"),
			readMigration(QStringLiteral("20261208120000-up-Add-fold-modes.sql")),
			readMigration(QStringLiteral("20261208120000-down.sql")));
		addMigration(20261229120000LL, QStringLiteral("Improve Markdown list and table rules"),
			readMigration(QStringLiteral("20261229120000-up-Improve-markdown-list-table.sql")),
			readMigration(QStringLiteral("20261229120000-down.sql")));

		textChunksContext->setVariable(QStringLiteral("encrypted"), false);
		textChunksContext->setVariable(QStringLiteral("migrations"), migrations);
		textChunksContext->setVariable(QStringLiteral("wal.checkInterval"), 60000);
		textChunksContext->setVariable(QStringLiteral("wal.maxSizeMb"), 10);

		databases = std::make_unique<DatabasesService>(
			&resources, controller->globalContext());
		languages = std::make_unique<LanguageService>(&resources);
		languages->setDefinitionProvider(std::make_unique<LanguageDbProvider>(databases.get()));

		if (!languages->usesDefinitionProvider() || languages->languages().isEmpty()) {
			errorText = QStringLiteral("Правила подсветки не загрузились из базы");
		}
	}

	~TestLanguageDatabase() = default;

	bool isValid() const {
		return errorText.isEmpty();
	}

	QString error() const {
		return errorText;
	}

	LanguageService* service() const {
		return languages.get();
	}

	Resources* resourcesPtr() {
		return &resources;
	}

	DatabasesService* databasesService() const {
		return databases.get();
	}

private:
	QTemporaryDir temporary;
	Resources resources;
	std::unique_ptr<TestLanguageController> controller;
	std::vector<std::shared_ptr<CommandContext>> contexts;
	std::unique_ptr<DatabasesService> databases;
	std::unique_ptr<LanguageService> languages;
	QString errorText;
};
