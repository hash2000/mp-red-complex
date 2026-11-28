#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Resources/db/sqlite/migration_manager.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/Resources/resources.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <memory>
#include <vector>

class TestController : public CommandController {
public:
  explicit TestController(Resources* resources) : CommandController(resources) {}
  CommandProcessor* commandProcessor() const override { return nullptr; }
  ServicesRegistry* services() const override { return nullptr; }
private:
  void initContext() override {}
};

class TestDatabasesService : public QObject {
  Q_OBJECT
private slots:
  void init();
  void defaultAliasAndCaseSensitivePath();
  void relativePathUsesDataDirectory();
  void connectByTypeAndPath();
  void chronologicalMultiStatementMigrations();
  void retryAfterFailedMigration();
  void encryptedDatabase();
  void encryptedDatabaseRestrictedByProfile();
  void registryCreateCopyRemove();
  void rollbackIsAtomic();

private:
  std::shared_ptr<CommandContext> addType(TestController& controller, const QString& name,
    bool encrypted = false, const QVariantList& migrations = {},
    int checkInterval = 60000, int maxSizeMb = 20);

  std::shared_ptr<CommandContext> _databaseContext;
  std::shared_ptr<CommandContext> _typesContext;
  std::vector<std::shared_ptr<CommandContext>> _typeContexts;
};

static QVariantMap migration(qint64 version, const QString& up, const QString& down = {}) {
  return {{"version", version}, {"description", QString::number(version)}, {"up", up}, {"down", down}};
}

std::shared_ptr<CommandContext> TestDatabasesService::addType(TestController& controller,
  const QString& name, bool encrypted, const QVariantList& migrations, int checkInterval,
  int maxSizeMb) {
  if (!_databaseContext) {
    _databaseContext = controller.globalContext()->context(QStringLiteral(".database"));
    if (!_databaseContext) {
      _databaseContext = controller.globalContext()->createScopedContext(
        QStringLiteral("database"));
    }
  }
  if (!_typesContext) {
    _typesContext = controller.globalContext()->context(QStringLiteral(".database.types"));
    if (!_typesContext) {
      _typesContext = _databaseContext->createScopedContext(QStringLiteral("types"));
    }
  }

  auto context = _typesContext->createScopedContext(name);
  context->setVariable(QStringLiteral("encrypted"), encrypted);
  context->setVariable(QStringLiteral("migrations"), migrations);
  context->setVariable(QStringLiteral("wal.checkInterval"), checkInterval);
  context->setVariable(QStringLiteral("wal.maxSizeMb"), maxSizeMb);
  _typeContexts.push_back(context);
  return context;
}

void TestDatabasesService::init() {
  _databaseContext.reset();
  _typesContext.reset();
  _typeContexts.clear();
}

void TestDatabasesService::defaultAliasAndCaseSensitivePath() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", QDir(dir.path()).filePath("MixedCase"));
  TestController controller(&resources);
  addType(controller, "custom");
  DatabasesService service(&resources, controller.globalContext());
  auto* db = service.connection("Custom");
  QVERIFY(db);
  QCOMPARE(db->databaseName(),
    QFileInfo(QDir(dir.path()).filePath("MixedCase/custom.db")).absoluteFilePath());
  QCOMPARE(service.connection("CUSTOM"), db);
  QVERIFY(!service.connection("../escape"));
  service.cleadEncryptionKey();
}

void TestDatabasesService::relativePathUsesDataDirectory() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", QDir(dir.path()).filePath("data"));
  TestController controller(&resources);
  addType(controller, "custom");
  DatabasesService service(&resources, controller.globalContext());

  const auto dataDir = QDir(dir.path()).filePath("data");
  auto* db = service.connection("custom", "CustomDir/MyData.db");
  QVERIFY(db);
  QCOMPARE(db->databaseName(),
    QFileInfo(QDir(dataDir).filePath("CustomDir/MyData.db")).absoluteFilePath());

  // Относительный путь не должен выходить за каталог данных профиля.
  QVERIFY(!service.connection("custom", "../escape.db"));
}

void TestDatabasesService::connectByTypeAndPath() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", QDir(dir.path()).filePath("data"));
  TestController controller(&resources);
  addType(controller, "system_router", false,
    {migration(1, "CREATE TABLE nodes (id INTEGER PRIMARY KEY);")});
  DatabasesService service(&resources, controller.globalContext());

  auto* first = service.connection("system_router", "router_a.db");
  QVERIFY(first);
  auto* second = service.connection("system_router", "router_b.db");
  QVERIFY(second);
  QVERIFY(first != second);
  QVERIFY(QFile::exists(QDir(dir.path()).filePath("data/router_a.db")));
  QVERIFY(QFile::exists(QDir(dir.path()).filePath("data/router_b.db")));
}

void TestDatabasesService::chronologicalMultiStatementMigrations() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", dir.path());
  TestController controller(&resources);
  const qint64 first = 20251113181900LL;
  const qint64 second = 20261113181900LL;
  addType(controller, "sample", false, QVariantList{
    migration(second, "INSERT INTO timeline VALUES (2);"),
    migration(first, "CREATE TABLE timeline (value INTEGER); INSERT INTO timeline VALUES (1);")
  });
  DatabasesService service(&resources, controller.globalContext());
  auto* db = service.connection("sample");
  QVERIFY(db);
  auto reader = db->executeQuery("SELECT value FROM timeline ORDER BY rowid");
  QVERIFY(reader);
  QVERIFY(reader->next());
  QCOMPARE(reader->value(0).toInt(), 1);
  QVERIFY(reader->next());
  QCOMPARE(reader->value(0).toInt(), 2);
  reader.reset();
  auto versions = db->executeQuery("SELECT version FROM _migrations ORDER BY version");
  QVERIFY(versions);
  QVERIFY(versions->next());
  QCOMPARE(versions->value(0).toLongLong(), first);
  QVERIFY(versions->next());
  QCOMPARE(versions->value(0).toLongLong(), second);
  versions.reset();
  service.reloadAliases();
  _typeContexts.back()->setVariable("migrations", QVariantList{});
  QVERIFY(service.connection("sample"));
}

void TestDatabasesService::retryAfterFailedMigration() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", dir.path());
  TestController controller(&resources);
  auto type = addType(controller, "retry", false,
    {migration(1, "CREATE TABLE retry (v INTEGER); INVALID SQL;")});
  DatabasesService service(&resources, controller.globalContext());
  QVERIFY(!service.connection("retry"));
  type->setVariable("migrations", QVariantList{
    migration(1, "CREATE TABLE retry (v INTEGER); INSERT INTO retry VALUES (42);")});
  auto* db = service.connection("retry");
  QVERIFY(db);
  auto reader = db->executeQuery("SELECT v FROM retry");
  QVERIFY(reader);
  QVERIFY(reader->next());
  QCOMPARE(reader->value(0).toInt(), 42);
}

void TestDatabasesService::encryptedDatabase() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", dir.path());
  TestController controller(&resources);
  addType(controller, "secret", true);
  DatabasesService service(&resources, controller.globalContext());
  QVERIFY(!service.connection("secret"));
  service.setEncryptionKey(QByteArray(32, 'a'));
  auto* db = service.connection("secret");
  QVERIFY(db);
  QVERIFY(db->execute("CREATE TABLE secret (v TEXT); INSERT INTO secret VALUES ('private');"));
  service.cleadEncryptionKey();
  QFile file(QDir(dir.path()).filePath("secret.db"));
  QVERIFY(file.open(QIODevice::ReadOnly));
  QVERIFY(file.read(16) != QByteArray("SQLite format 3\0", 16));
  file.close();
  service.setEncryptionKey(QByteArray(32, 'b'));
  QVERIFY(!service.connection("secret"));
  service.setEncryptionKey(QByteArray(32, 'a'));
  QVERIFY(service.connection("secret"));
}

void TestDatabasesService::encryptedDatabaseRestrictedByProfile() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", dir.path());
  resources.Directories.set("path.profiles", QDir(dir.path()).filePath("profiles"));
  TestController controller(&resources);
  addType(controller, "secret", true);
  DatabasesService service(&resources, controller.globalContext());
  service.setEncryptionKey(QByteArray(32, 'a'));

  // Профиль неавторизованного пользователя: зашифрованная база недоступна,
  // даже если ключ установлен.
  QVERIFY(resources.selectProfile("default"));
  QVERIFY(!resources.allowsEncryptedStores());
  QVERIFY(!service.connection("secret"));

  // Профиль авторизованного пользователя открывает базу.
  QVERIFY(resources.selectProfile("abc123"));
  QVERIFY(resources.allowsEncryptedStores());
  QVERIFY(service.connection("secret"));

  // Возврат к default закрывает доступ, в том числе к уже открытому
  // соединению.
  QVERIFY(resources.selectProfile("default"));
  QVERIFY(!service.connection("secret"));
}

void TestDatabasesService::registryCreateCopyRemove() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  Resources resources;
  resources.Directories.set("path.profile", dir.path());
  resources.Directories.set("path.databases", QDir(dir.path()).filePath("data"));
  TestController controller(&resources);
  addType(controller, "system_router", false,
    {migration(1, "CREATE TABLE nodes (id INTEGER PRIMARY KEY, name TEXT);")});
  DatabasesService service(&resources, controller.globalContext());

  const auto defaultInfo = service.database("system_router");
  QVERIFY(defaultInfo);
  QVERIFY(defaultInfo->isDefault);
  QVERIFY(defaultInfo->system);

  QString error;
  QVERIFY2(service.createDatabase("router_2", "system_router", {}, &error), qPrintable(error));
  auto created = service.database("router_2");
  QVERIFY(created);
  QVERIFY(!created->isDefault);
  QVERIFY(created->fileExists);
  QVERIFY(created->resolvedPath.endsWith("data/router_2.db")
    || created->resolvedPath.endsWith("data\\router_2.db"));

  // Путь по умолчанию создаётся в каталоге data профиля.
  QCOMPARE(service.databases("system_router").size(), 2);

  // Копия сохраняет данные исходной базы.
  auto* source = service.connection("system_router");
  QVERIFY(source);
  QVERIFY(source->execute("INSERT INTO nodes (name) VALUES ('test');"));
  QVERIFY2(service.copyDatabase("system_router", "router_copy", {}, &error), qPrintable(error));
  auto* copy = service.connection("router_copy");
  QVERIFY(copy);
  auto reader = copy->executeQuery("SELECT name FROM nodes");
  QVERIFY(reader);
  QVERIFY(reader->next());
  QCOMPARE(reader->value(0).toString(), QString("test"));
  reader.reset();

  // Базу по умолчанию удалить нельзя.
  QVERIFY(!service.removeDatabase("system_router", true, &error));
  // Пользовательская база удаляется вместе с файлом.
  const auto copyPath = service.databasePath("router_copy");
  QVERIFY(QFile::exists(copyPath));
  QVERIFY2(service.removeDatabase("router_copy", true, &error), qPrintable(error));
  QVERIFY(!QFile::exists(copyPath));
  QVERIFY(!service.database("router_copy"));

  // Реестр сохраняется в профиле и перечитывается после reload.
  QVERIFY(QFile::exists(QDir(dir.path()).filePath("databases.yaml")));
  service.reloadDatabases();
  QVERIFY(service.database("router_2"));
  QVERIFY(!service.database("router_copy"));
}

void TestDatabasesService::rollbackIsAtomic() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  SQLiteConnection db;
  QVERIFY(db.open("file=" + QDir(dir.path()).filePath("rollback.db") + ";"));
  MigrationManager manager;
  manager.addMigration(20251113181900LL, "init",
    [](SQLiteConnection& c) { return c.execute("CREATE TABLE stuff (v INTEGER);"); },
    [](SQLiteConnection& c) { return c.execute("DROP TABLE stuff;"); });
  QVERIFY(manager.migrate(db));
  QVERIFY(db.execute("CREATE TRIGGER prevent_delete BEFORE DELETE ON _migrations BEGIN SELECT RAISE(ABORT, 'blocked'); END;"));
  QVERIFY(!manager.rollback(db));
  auto reader = db.executeQuery("SELECT count(*) FROM stuff");
  QVERIFY(reader);
  QVERIFY(reader->next());
  QCOMPARE(reader->value(0).toInt(), 0);
  reader.reset();
  QCOMPARE(manager.currentVersion(db), 20251113181900LL);
}

QTEST_GUILESS_MAIN(TestDatabasesService)
#include "test_databases_service.moc"
