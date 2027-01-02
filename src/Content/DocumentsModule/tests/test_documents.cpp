#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/DocumentsModule/services/document_sessions_service.h"
#include "Content/DocumentsModule/services/document_tags_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/Resources/resources.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <memory>
#include <vector>

namespace {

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

/// Временная база `documents` с миграцией из эталонной конфигурации.
class DocumentsDatabase {
public:
	DocumentsDatabase() {
		if (!temporary.isValid()) {
			errorText = QStringLiteral("Не удалось создать временный каталог");
			return;
		}

		const QDir root(temporary.path());
		resources.Directories.set(QStringLiteral("path.profile"), root.path());
		resources.Directories.set(QStringLiteral("path.profiles"),
			root.filePath(QStringLiteral("profiles")));
		resources.Directories.set(QStringLiteral("path.databases"),
			root.filePath(QStringLiteral("data")));
		resources.Directories.set(QStringLiteral("path.configurations"),
			QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)));
		if (!QDir().mkpath(root.filePath(QStringLiteral("profiles")))
			|| !resources.selectProfile(QStringLiteral("default"))) {
			errorText = QStringLiteral("Не удалось выбрать временный профиль");
			return;
		}

		controller = std::make_unique<TestController>(&resources);
		auto databaseContext = controller->globalContext()->createScopedContext(
			QStringLiteral("database"));
		auto typesContext = databaseContext->createScopedContext(QStringLiteral("types"));
		auto documentsContext = typesContext->createScopedContext(
			QStringLiteral("documents"));
		contexts.push_back(databaseContext);
		contexts.push_back(typesContext);
		contexts.push_back(documentsContext);

		const auto rootPath = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR);
		const auto readSql = [&rootPath](const QString& name) {
			QFile file(rootPath
				+ QStringLiteral("/database_types/migrations/documents/") + name);
			if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
				return QString();
			}
			return QString::fromUtf8(file.readAll());
		};

		QVariantList migrations;
		QVariantMap migration;
		migration.insert(QStringLiteral("version"), QVariant::fromValue<qint64>(
			20261213120000LL));
		migration.insert(QStringLiteral("description"),
			QStringLiteral("Initialize documents database"));
		migration.insert(QStringLiteral("up"),
			readSql(QStringLiteral("20261213120000-up-Initialize-database.sql")));
		migration.insert(QStringLiteral("down"),
			readSql(QStringLiteral("20261213120000-down.sql")));
		migrations.append(migration);

		documentsContext->setVariable(QStringLiteral("encrypted"), false);
		documentsContext->setVariable(QStringLiteral("migrations"), migrations);
		documentsContext->setVariable(QStringLiteral("wal.checkInterval"), 60000);
		documentsContext->setVariable(QStringLiteral("wal.maxSizeMb"), 20);

		databases = std::make_unique<DatabasesService>(
			&resources, controller->globalContext());
	}

	~DocumentsDatabase() = default;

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

class TestDocuments final : public QObject {
	Q_OBJECT

private slots:
	void tagsAreSeededAndEdited();
	void sessionsRoundTripTypedVariables();
	void sessionsAreReplacedAsOneSet();
};

void TestDocuments::tagsAreSeededAndEdited() {
	DocumentsDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));

	DocumentTagsService tags(database.service());
	QVERIFY(tags.availableTags().contains(QStringLiteral("buffer-editor")));

	const auto editorTags = tags.tagsForClass(
		QStringLiteral("Content.TextEditor.PagedText"));
	QVERIFY(editorTags.contains(QStringLiteral("buffer-editor")));
	QVERIFY(editorTags.contains(QStringLiteral("text-editor")));

	// Тег привязан к классу: его владелец находится обратным запросом.
	QVERIFY(tags.classesWithTag(QStringLiteral("buffer-editor"))
		.contains(QStringLiteral("Content.TextEditor.PagedText")));

	QString error;
	QVERIFY2(tags.setTagsForClass(QStringLiteral("Content.TextEditor.PagedText"),
		{ QStringLiteral("Editor"), QStringLiteral("custom"), QStringLiteral("editor") },
		&error), qPrintable(error));
	const auto updated = tags.tagsForClass(
		QStringLiteral("Content.TextEditor.PagedText"));
	QCOMPARE(updated, QStringList({ QStringLiteral("custom"), QStringLiteral("editor") }));
	QVERIFY(!tags.classesWithTag(QStringLiteral("buffer-editor"))
		.contains(QStringLiteral("Content.TextEditor.PagedText")));
}

void TestDocuments::sessionsRoundTripTypedVariables() {
	DocumentsDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));

	DocumentSessionsService sessions(database.service());

	DocumentSession first;
	first.documentId = QStringLiteral("doc-1");
	first.className = QStringLiteral("Content.FetchApi.FetchApi");
	first.xtype = QStringLiteral("fetch-api");
	first.title = QStringLiteral("https://example.com");
	first.glyph = QStringLiteral("🌐");
	first.order = 0;
	first.variables.insert(QStringLiteral("title"), QStringLiteral("https://example.com"));
	first.variables.insert(QStringLiteral("count"), 42);
	first.variables.insert(QStringLiteral("flag"), true);
	first.variables.insert(QStringLiteral("body"), QStringLiteral("{\"a\":1}"));
	first.variableMimeTypes.insert(QStringLiteral("body"),
		{ QStringLiteral("text/plain") });

	DocumentSession second;
	second.documentId = QStringLiteral("doc-2");
	second.className = QStringLiteral("Content.SystemRouter.SystemRouterNodeView");
	second.xtype = QStringLiteral("system-router-node-view");
	second.title = QStringLiteral("Узел");
	second.order = 1;
	second.variables.insert(QStringLiteral("nodeId"), 17);
	second.variables.insert(QStringLiteral("edit"), true);

	QString error;
	QVERIFY2(sessions.saveSessions({ first, second }, &error), qPrintable(error));

	const auto restored = sessions.loadSessions();
	QCOMPARE(restored.size(), 2);
	QCOMPARE(restored.at(0).documentId, first.documentId);
	QCOMPARE(restored.at(0).title, first.title);
	QCOMPARE(restored.at(0).variables.value(QStringLiteral("count")).toInt(), 42);
	QCOMPARE(restored.at(0).variables.value(QStringLiteral("flag")).toBool(), true);
	QCOMPARE(restored.at(0).variables.value(QStringLiteral("body")).toString(),
		QStringLiteral("{\"a\":1}"));
	QCOMPARE(restored.at(0).variableMimeTypes.value(QStringLiteral("body")),
		QStringList({ QStringLiteral("text/plain") }));

	// Тип значения сохраняется: nodeId остаётся числом, флаг — bool.
	QCOMPARE(restored.at(1).variables.value(QStringLiteral("nodeId")).toInt(), 17);
	QCOMPARE(restored.at(1).variables.value(QStringLiteral("edit")).toBool(), true);
}

void TestDocuments::sessionsAreReplacedAsOneSet() {
	DocumentsDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));

	DocumentSessionsService sessions(database.service());

	DocumentSession oldSession;
	oldSession.documentId = QStringLiteral("old");
	oldSession.xtype = QStringLiteral("text-editor");
	QVERIFY(sessions.saveSessions({ oldSession }));

	DocumentSession newSession;
	newSession.documentId = QStringLiteral("new");
	newSession.xtype = QStringLiteral("fetch-api");
	QVERIFY(sessions.saveSessions({ newSession }));

	const auto restored = sessions.loadSessions();
	QCOMPARE(restored.size(), 1);
	QCOMPARE(restored.first().documentId, QStringLiteral("new"));

	QVERIFY(sessions.clearSessions());
	QVERIFY(sessions.loadSessions().isEmpty());
}

QTEST_MAIN(TestDocuments)
#include "test_documents.moc"
