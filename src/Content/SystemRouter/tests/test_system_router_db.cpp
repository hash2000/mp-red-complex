#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/SystemRouter/data_providers/system_router_data_provider_db.h"
#include "Content/SystemRouter/documents/system_router_tree_document.h"
#include "Content/SystemRouter/widgets/system_router_databases_widget.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/commands/system_router_routes_command.h"
#include "Content/SystemRouter/services/system_router_document_state_clipboard.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_widget.h"
#include "Libs/BaseWidgets/widgets/glyph_tool_button.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Resources/resources.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest/QtTest>

#include <memory>

namespace {

constexpr qint64 kMigrationVersion = 20261128090000LL;

/// SQL-файл миграции из эталонной конфигурации: тесты работают с той же
/// схемой, что и приложение, а не с её копией в тесте.
QString migrationSql(const QString& fileName) {
	QFile file(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/system_router/") + fileName);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		qWarning() << "TestSystemRouterDb: cannot read migration" << fileName;
		return {};
	}

	return QString::fromUtf8(file.readAll());
}

class TestServices : public ServicesRegistry {
public:
	template<typename T>
	void add(std::unique_ptr<T> service) {
		registerService<T>(std::move(service));
	}
};

class TestController : public CommandController {
public:
	explicit TestController(Resources* resources)
		: CommandController(resources) {
	}

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return const_cast<TestServices*>(&_services);
	}

	TestServices& testServices() {
		return _services;
	}

private:
	void initContext() override {
	}

	mutable TestServices _services;
};

} // namespace

class TestSystemRouterDb : public QObject {
	Q_OBJECT
private slots:
	void init();
	void cleanup();

	void propertyValuesAreStoredInline();
	void readsPropertyValuesFromTable();
	void routesCommand();
	void documentStateClipboardCreatesRestoreScript();
	void migrationDescribesCurrentSchema();
	void switchesDatabases();
	void treeDocumentSelectsDatabase();
	void databasesWidgetListsRouterDatabases();
	void databasesWidgetUsesGlyphButtonsAndScopeDialog();

private:
	std::unique_ptr<QTemporaryDir> _directory;
	std::unique_ptr<Resources> _resources;
	std::unique_ptr<TestController> _controller;
	std::shared_ptr<CommandContext> _databaseContext;
	std::shared_ptr<CommandContext> _typesContext;
	std::shared_ptr<CommandContext> _storeContext;
	std::unique_ptr<DatabasesService> _databases;
};

void TestSystemRouterDb::init() {
	_directory = std::make_unique<QTemporaryDir>();
	QVERIFY(_directory->isValid());

	_resources = std::make_unique<Resources>();
	_resources->Directories.set(QStringLiteral("path.profile"), _directory->path());
	_resources->Directories.set(QStringLiteral("path.databases"), _directory->path());

	_controller = std::make_unique<TestController>(_resources.get());
	_databaseContext = _controller->globalContext()->createScopedContext(QStringLiteral("database"));
	_typesContext = _databaseContext->createScopedContext(QStringLiteral("types"));
	_storeContext = _typesContext->createScopedContext(QStringLiteral("system_router"));

	QVariantMap migration;
	migration.insert(QStringLiteral("version"), QVariant::fromValue(kMigrationVersion));
	migration.insert(QStringLiteral("description"), QStringLiteral("Initialize database"));
	migration.insert(QStringLiteral("up"),
		migrationSql(QStringLiteral("20261128090000-up-Initialize-database.sql")));
	migration.insert(QStringLiteral("down"),
		migrationSql(QStringLiteral("20261128090000-down.sql")));
	QVERIFY2(!migration.value(QStringLiteral("up")).toString().isEmpty(),
		"не найден SQL миграции system_router");
	_storeContext->setVariable(QStringLiteral("migrations"), QVariantList{ migration });

	_databases = std::make_unique<DatabasesService>(_resources.get(),
		_controller->globalContext());
}

void TestSystemRouterDb::cleanup() {
	_databases.reset();
	_storeContext.reset();
	_typesContext.reset();
	_databaseContext.reset();
	_controller.reset();
	_resources.reset();
	_directory.reset();
}

void TestSystemRouterDb::propertyValuesAreStoredInline() {
	SystemRouterDataProviderDb nodes(_databases.get());
	auto node = nodes.createTreeNode();
	QVERIFY(node);

	const QString script = QStringLiteral("line1\nline2 \"quoted\"");
	node->setName(QStringLiteral("Узел"));
	node->setProperty(QStringLiteral("script"), script);
	node->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });
	node->setProperty(QStringLiteral("user"), QStringLiteral("admin"));
	node->setPropertyMimeTypes(QStringLiteral("user"),
		{ QString::fromLatin1(SystemRouterMime::kCommandParameter),
			QStringLiteral("text/plain") });

	QVERIFY(nodes.add(node));
	const auto loaded = nodes.getNode(node->id());
	QVERIFY(loaded);
	QCOMPARE(loaded->properties().value(QStringLiteral("script")).toString(), script);
	QCOMPARE(loaded->properties().value(QStringLiteral("user")).toString(),
		QStringLiteral("admin"));

	// Значения лежат в nodes_properties.value как есть: ни блоков, ни записи
	// команды нет.
	auto* connection = _databases->connection(QStringLiteral("system_router"));
	QVERIFY(connection);
	auto stored = connection->prepare(QStringLiteral(
		"select value from nodes_properties where source_id = :id and name = 'script'"));
	QVERIFY(stored);
	stored->bindValue(QStringLiteral(":id"), node->id());
	QVERIFY(stored->next());
	QCOMPARE(stored->value(QStringLiteral("value")).toString(), script);
}

void TestSystemRouterDb::readsPropertyValuesFromTable() {
	auto* connection = _databases->connection(QStringLiteral("system_router"));
	QVERIFY(connection);
	QVERIFY(connection->execute(QStringLiteral("insert into nodes (name) values ('node')")));

	auto nodeId = connection->executeQuery(
		QStringLiteral("select max(id) as id from nodes"));
	QVERIFY(nodeId);
	QVERIFY(nodeId->next());
	const auto id = nodeId->value(QStringLiteral("id")).toLongLong();

	// Значение свойства читается из nodes_properties.value как текст.
	const QString value = QStringLiteral("line1\nline2 \"quoted\"");
	QVERIFY(connection->execute(QStringLiteral(
		"insert into nodes_properties (source_id, name, value) "
		"values (%1, 'p', '%2')").arg(id).arg(QString(value).replace(QLatin1Char('\''),
			QStringLiteral("''")))));
	QVERIFY(connection->execute(QStringLiteral(
		"insert into nodes_properties_mime_types (source_id, property_name, name) "
		"values (%1, 'p', 'text/x-multiline')").arg(id)));

	SystemRouterDataProviderDb nodes(_databases.get());
	const auto loaded = nodes.getNode(QVariant::fromValue<qint64>(id));
	QVERIFY(loaded);
	QCOMPARE(loaded->properties().value(QStringLiteral("p")).toString(), value);
}

void TestSystemRouterDb::routesCommand() {
	SystemRouterDataProviderDb provider(_databases.get());
	auto service = std::make_unique<SystemRouterService>(&provider);
	auto* routerService = service.get();
	_controller->testServices().add(std::move(service));

	const auto root = routerService->createItem({}, QStringLiteral("root"));
	QVERIFY(root);
	const auto child = routerService->createItem(root->id(), QStringLiteral("child"),
		{ { QStringLiteral("kind"), QStringLiteral("test") } });
	QVERIFY(child);

	QCOMPARE(routerService->allNodes().size(), 2);

	QSignalSpy spy(_controller.get(), &CommandController::outputRequested);
	auto context = _controller->globalContext()->createScopedContext(QStringLiteral("routes"));
	SystemRouterRoutesCommand command;
	QVERIFY(command.execute(context));
	QTRY_VERIFY(!spy.isEmpty());

	const auto output = spy.takeLast();
	QCOMPARE(output.at(2).toString(), QString::fromLatin1(kCommandPrintStyle_Table));
	const auto html = output.at(0).toString();
	QVERIFY(html.contains(QStringLiteral("root")));
	QVERIFY(html.contains(QStringLiteral("child")));
	QVERIFY(html.contains(QStringLiteral("kind")));
}

void TestSystemRouterDb::documentStateClipboardCreatesRestoreScript() {
	SystemRouterDocumentStateClipboard clipboard;

	// Имя контекста в текст не зашивается: оно подставляется при выполнении
	// из параметра destination-context-name.
	QString error;
	const auto script = clipboard.createRestoreCommand(&error);
	QVERIFY2(!script.isEmpty(), qPrintable(error));
	QCOMPARE(script,
		QStringLiteral("variable action=set-many, context={{destination-context-name}}"));
}

void TestSystemRouterDb::migrationDescribesCurrentSchema() {
	// Схема создана миграцией из эталонной конфигурации (см. init()).
	auto* connection = _databases->connection(QStringLiteral("system_router"));
	QVERIFY(connection);

	QStringList tables;
	auto tableList = connection->executeQuery(QStringLiteral(
		"select name from sqlite_master where type = 'table' "
		"and name not like 'sqlite_%' order by name"));
	QVERIFY(tableList);
	while (tableList->next()) {
		tables << tableList->value(QStringLiteral("name")).toString();
	}

	// Схема хранилища — только три таблицы: значения свойств (включая скрипты
	// команд) хранятся в nodes_properties. `_migrations` — служебная таблица
	// MigrationManager, к схеме хранилища она не относится.
	tables.removeAll(QStringLiteral("_migrations"));
	QCOMPARE(tables, QStringList({ QStringLiteral("nodes"),
		QStringLiteral("nodes_properties"),
		QStringLiteral("nodes_properties_mime_types") }));

	// JSON-колонки data у узла нет, зато есть признак «узел всегда открыт».
	QStringList nodeColumns;
	auto nodeInfo = connection->executeQuery(QStringLiteral("pragma table_info(nodes)"));
	QVERIFY(nodeInfo);
	while (nodeInfo->next()) {
		nodeColumns << nodeInfo->value(QStringLiteral("name")).toString();
	}
	QVERIFY2(!nodeColumns.contains(QStringLiteral("data")),
		qPrintable(nodeColumns.join(QStringLiteral(", "))));
	QVERIFY(nodeColumns.contains(QStringLiteral("expanded")));
}

void TestSystemRouterDb::switchesDatabases() {
	QString error;
	QVERIFY2(_databases->createDatabase(QStringLiteral("router_2"),
		QStringLiteral("system_router"), QString(), &error), qPrintable(error));

	SystemRouterService service(_databases.get());
	QCOMPARE(service.database(), QStringLiteral("system_router"));
	auto* firstProvider = service.dataProvider();

	auto firstRoot = service.createItem({}, QStringLiteral("Корень первой базы"));
	QVERIFY(firstRoot);

	QVERIFY2(service.setDatabase(QStringLiteral("router_2")), qPrintable(service.lastError()));
	QCOMPARE(service.database(), QStringLiteral("router_2"));
	QVERIFY(service.dataProvider() != firstProvider);
	QVERIFY(service.rootNodes().empty());

	auto secondRoot = service.createItem({}, QStringLiteral("Корень второй базы"));
	QVERIFY(secondRoot);

	QVERIFY(service.setDatabase(QStringLiteral("system_router")));
	const auto roots = service.rootNodes();
	QCOMPARE(roots.size(), size_t(1));
	QCOMPARE(roots.front()->name(), QStringLiteral("Корень первой базы"));

	// База другого типа сервису не подходит.
	QVERIFY(!service.setDatabase(QStringLiteral("unknown")));
	QVERIFY(!service.lastError().isEmpty());
}

void TestSystemRouterDb::treeDocumentSelectsDatabase() {
	QString error;
	QVERIFY2(_databases->createDatabase(QStringLiteral("router_2"),
		QStringLiteral("system_router"), QString(), &error), qPrintable(error));

	SystemRouterService service(_databases.get());
	SystemRouterTreeDocument document(&service);

	auto* combo = document.findChild<QComboBox*>(QStringLiteral("SystemRouterDatabaseCombo"));
	QVERIFY(combo);
	QCOMPARE(combo->count(), 2);
	QCOMPARE(combo->currentData().toString(), QStringLiteral("system_router"));

	auto* manage = document.findChild<QToolButton*>(
		QStringLiteral("SystemRouterManageDatabases"));
	QVERIFY(manage);

	const int index = combo->findData(QStringLiteral("router_2"));
	QVERIFY(index >= 0);
	combo->setCurrentIndex(index);
	QCOMPARE(service.database(), QStringLiteral("router_2"));
	QCOMPARE(document.tree()->provider(), service.dataProvider());
}

void TestSystemRouterDb::databasesWidgetListsRouterDatabases() {
	QString error;
	QVERIFY2(_databases->createDatabase(QStringLiteral("router_2"),
		QStringLiteral("system_router"), QString(), &error), qPrintable(error));

	SystemRouterDatabasesWidget widget(_databases.get());
	auto* list = widget.findChild<QTreeWidget*>(QStringLiteral("SystemRouterDatabasesList"));
	QVERIFY(list);
	QCOMPARE(list->topLevelItemCount(), 2);

	auto* deleteButton = widget.findChild<GlyphToolButton*>(
		QStringLiteral("SystemRouterDatabasesDelete"));
	QVERIFY(deleteButton);
	const QList<QPair<QString, QString>> buttonNames = {
		{ QStringLiteral("SystemRouterDatabasesCreate"), QStringLiteral("Создать") },
		{ QStringLiteral("SystemRouterDatabasesCopy"), QStringLiteral("Копировать") },
		{ QStringLiteral("SystemRouterDatabasesDelete"), QStringLiteral("Удалить") },
		{ QStringLiteral("SystemRouterDatabasesRefresh"), QStringLiteral("Обновить") },
	};
	for (const auto& [objectName, label] : buttonNames) {
		auto* button = widget.findChild<GlyphToolButton*>(objectName);
		QVERIFY2(button, qPrintable(objectName));
		QVERIFY(!button->text().isEmpty());
		QVERIFY(button->text() != label);
		QVERIFY(!button->toolTip().isEmpty());
	}

	QVERIFY(widget.selectDatabase(QStringLiteral("system_router")));
	QVERIFY(!deleteButton->isEnabled());
	QVERIFY(widget.selectDatabase(QStringLiteral("router_2")));
	QVERIFY(deleteButton->isEnabled());
}

void TestSystemRouterDb::databasesWidgetUsesGlyphButtonsAndScopeDialog() {
	const QString personalDir = QDir(_directory->path()).filePath(QStringLiteral("personal_data"));
	const QString sharedDir = QDir(_directory->path()).filePath(QStringLiteral("shared_data"));
	_resources->Directories.set(QStringLiteral("path.databases"), personalDir);
	_resources->Directories.set(QStringLiteral("path.databases.shared"), sharedDir);
	_resources->Directories.set(QStringLiteral("path.databases.registry"),
		QDir(_directory->path()).filePath(QStringLiteral("user/databases.yaml")));
	_resources->Directories.set(QStringLiteral("path.databases.system_router.file"),
		QDir(sharedDir).filePath(QStringLiteral("system_router.db")));
	_resources->Directories.set(QStringLiteral("path.profiles"),
		QDir(_directory->path()).filePath(QStringLiteral("profiles")));
	QVERIFY(_resources->selectProfile(QStringLiteral("userhash")));
	_databases->setEncryptionKey(QByteArray(32, 'k'));

	SystemRouterDatabasesWidget widget(_databases.get());

	struct DialogSnapshot {
		bool found = false;
		bool hasPathEdit = false;
		bool hasBrowse = false;
		bool personalHidden = true;
		bool personalChecked = false;
	};
	const auto runDialog = [&](const QString& name, bool personal) {
		DialogSnapshot snapshot;
		QTimer::singleShot(0, [&] {
			auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			if (!dialog) {
				return;
			}
			snapshot.found = true;
			snapshot.hasPathEdit = dialog->findChild<QLineEdit*>(
				QStringLiteral("SystemRouterDatabasePath")) != nullptr;
			snapshot.hasBrowse = dialog->findChild<QWidget*>(
				QStringLiteral("SystemRouterDatabaseBrowse")) != nullptr;
			auto* personalButton = dialog->findChild<QRadioButton*>(
				QStringLiteral("SystemRouterDatabaseScopePersonal"));
			if (personalButton) {
				snapshot.personalHidden = personalButton->isHidden();
				if (personal) {
					personalButton->click();
				}
				snapshot.personalChecked = personalButton->isChecked();
			}
			auto* nameEdit = dialog->findChild<QLineEdit*>(QStringLiteral("SystemRouterDatabaseName"));
			if (nameEdit) {
				nameEdit->setText(name);
			}
			if (!personal) {
				auto* sharedButton = dialog->findChild<QRadioButton*>(
					QStringLiteral("SystemRouterDatabaseScopeShared"));
				if (sharedButton) {
					sharedButton->click();
				}
			}
			auto* buttons = dialog->findChild<QDialogButtonBox*>(
				QStringLiteral("SystemRouterDatabaseButtons"));
			if (buttons) {
				buttons->button(QDialogButtonBox::Ok)->click();
			}
		});
		widget.createDatabase();
		return snapshot;
	};

	const auto personalDialog = runDialog(QStringLiteral("router_personal"), true);
	QVERIFY(personalDialog.found);
	QVERIFY(!personalDialog.hasPathEdit);
	QVERIFY(!personalDialog.hasBrowse);
	QVERIFY(!personalDialog.personalHidden);
	QVERIFY(personalDialog.personalChecked);

	const auto personalInfo = _databases->database(QStringLiteral("router_personal"));
	QVERIFY(personalInfo);
	QVERIFY(personalInfo->encrypted && !personalInfo->shared);
	QVERIFY(QFileInfo(personalInfo->resolvedPath).absolutePath()
		== QFileInfo(personalDir).absoluteFilePath());
	QFile personalFile(personalInfo->resolvedPath);
	QVERIFY(personalFile.open(QIODevice::ReadOnly));
	QVERIFY(personalFile.read(16) != QByteArray("SQLite format 3\0", 16));
	personalFile.close();

	const auto sharedDialog = runDialog(QStringLiteral("router_common"), false);
	QVERIFY(sharedDialog.found);
	QVERIFY(!sharedDialog.personalChecked);
	const auto sharedInfo = _databases->database(QStringLiteral("router_common"));
	QVERIFY(sharedInfo);
	QVERIFY(!sharedInfo->encrypted && sharedInfo->shared);
	QVERIFY(QFileInfo(sharedInfo->resolvedPath).absolutePath()
		== QFileInfo(sharedDir).absoluteFilePath());

	// До входа выбор личной базы скрыт, создаётся только общая незашифрованная.
	QVERIFY(_resources->selectProfile(QStringLiteral("default")));
	const auto guestDialog = runDialog(QStringLiteral("router_guest"), false);
	QVERIFY(guestDialog.found);
	QVERIFY(guestDialog.personalHidden);
	const auto guestInfo = _databases->database(QStringLiteral("router_guest"));
	QVERIFY(guestInfo && guestInfo->shared && !guestInfo->encrypted);
	QVERIFY(QFileInfo(guestInfo->resolvedPath).absolutePath()
		== QFileInfo(sharedDir).absoluteFilePath());
	_databases->cleadEncryptionKey();
}

QTEST_MAIN(TestSystemRouterDb)
#include "test_system_router_db.moc"
