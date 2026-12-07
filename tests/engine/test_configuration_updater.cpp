#include "test_command.h"
#include "Libs/Engine/configuration/configuration_updater.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

namespace {

bool writeFile(const QString& path, const QByteArray& contents) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile file(path);
	return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
		&& file.write(contents) == contents.size();
}

QByteArray readFile(const QString& path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return { };
	}

	return file.readAll();
}

bool seedReference(const QDir& reference) {
	return writeFile(reference.filePath(QStringLiteral("bootstrap.yaml")),
			"version: \"2.0\"\n")
		&& writeFile(reference.filePath(QStringLiteral("applications/base/main.yaml")),
			"define:\n  name: NewViewport\n  xtype: NewViewport\n")
		&& writeFile(reference.filePath(
			QStringLiteral("assets/themes/dark/stylesheets/index.yaml")),
			"items: []\n")
		&& writeFile(reference.filePath(
			QStringLiteral("database_types/accounts.yaml")),
			"description: new accounts\n");
}

bool seedWorking(const QDir& working) {
	return writeFile(working.filePath(QStringLiteral("bootstrap.yaml")),
			"version: \"1.0\"\n")
		&& writeFile(working.filePath(QStringLiteral("applications/base/main.yaml")),
			"define:\n  name: OldViewport\n  xtype: OldViewport\n")
		&& writeFile(working.filePath(QStringLiteral("applications/legacy/main.yaml")),
			"define:\n  name: LegacyViewport\n")
		&& writeFile(working.filePath(
			QStringLiteral("assets/themes/dark/stylesheets/index.yaml")),
			"items:\n  - base\n")
		&& writeFile(working.filePath(QStringLiteral("database_types/old_type.yaml")),
			"description: old type\n")
		&& writeFile(working.filePath(QStringLiteral("extra.txt")),
			"extra\n")
		&& writeFile(working.filePath(QStringLiteral("data/alpha.db")),
			"database\n")
		&& writeFile(working.filePath(QStringLiteral("users/hash/user.txt")),
			"user\n")
		&& writeFile(working.filePath(QStringLiteral("profiles/default/appearance.yaml")),
			"theme: dark\n")
		&& writeFile(working.filePath(QStringLiteral("backups/alpha/backup.db")),
			"backup\n")
		&& writeFile(working.filePath(QStringLiteral("tools/tool.exe")),
			"tool\n")
		&& writeFile(working.filePath(QStringLiteral("databases.yaml")),
			"items: []\n");
}

} // namespace

void TestEngine::testConfigurationUpdater_CheckResetKeepsExtras() {
	QTemporaryDir referenceDirectory;
	QTemporaryDir workingDirectory;
	QVERIFY(referenceDirectory.isValid());
	QVERIFY(workingDirectory.isValid());

	QDir reference(referenceDirectory.path());
	QDir working(workingDirectory.path());
	QVERIFY(seedReference(reference));
	QVERIFY(seedWorking(working));

	ConfigurationUpdater updater(reference, working);
	const auto result = updater.apply(ConfigurationUpdater::Mode::CheckReset);
	QVERIFY2(result.success, qPrintable(result.description()));
	QCOMPARE(result.copiedFiles, 4);
	QCOMPARE(result.removedEntries, 0);
	QVERIFY(result.archivePath.isEmpty());

	// Файлы эталона скопированы и перезаписаны.
	QCOMPARE(readFile(working.filePath(QStringLiteral("bootstrap.yaml"))),
		QByteArray("version: \"2.0\"\n"));
	QVERIFY(readFile(working.filePath(
		QStringLiteral("applications/base/main.yaml"))).contains("NewViewport"));
	QVERIFY(readFile(working.filePath(
		QStringLiteral("database_types/accounts.yaml"))).contains("new accounts"));

	// Лишние файлы рабочей копии не удалены.
	QVERIFY(QFileInfo::exists(working.filePath(
		QStringLiteral("applications/legacy/main.yaml"))));
	QVERIFY(QFileInfo::exists(working.filePath(
		QStringLiteral("database_types/old_type.yaml"))));
	QVERIFY(QFileInfo::exists(working.filePath(QStringLiteral("extra.txt"))));

	// Пользовательские данные не тронуты.
	QCOMPARE(readFile(working.filePath(QStringLiteral("data/alpha.db"))),
		QByteArray("database\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("users/hash/user.txt"))),
		QByteArray("user\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("profiles/default/appearance.yaml"))),
		QByteArray("theme: dark\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("backups/alpha/backup.db"))),
		QByteArray("backup\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("tools/tool.exe"))),
		QByteArray("tool\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("databases.yaml"))),
		QByteArray("items: []\n"));

	// Check reset не создаёт архив.
	QVERIFY(!QFileInfo::exists(working.filePath(QStringLiteral("backups/configuration"))));
}

void TestEngine::testConfigurationUpdater_HardResetArchivesAndRemovesExtras() {
	QTemporaryDir referenceDirectory;
	QTemporaryDir workingDirectory;
	QVERIFY(referenceDirectory.isValid());
	QVERIFY(workingDirectory.isValid());

	QDir reference(referenceDirectory.path());
	QDir working(workingDirectory.path());
	QVERIFY(seedReference(reference));
	QVERIFY(seedWorking(working));

	// В рабочей копии есть неизвестный файл в общем каталоге: hard reset
	// должен удалить и его, но сначала сохранить в архиве.
	QVERIFY(writeFile(working.filePath(QStringLiteral("assets/stale.txt")), "stale\n"));

	ConfigurationUpdater updater(reference, working);
	const auto result = updater.apply(ConfigurationUpdater::Mode::HardReset);
	QVERIFY2(result.success, qPrintable(result.description()));
	QCOMPARE(result.copiedFiles, 4);
	QVERIFY(result.removedEntries > 0);
	QCOMPARE(result.archivedFiles, 7);
	QVERIFY(!result.archivePath.isEmpty());
	QVERIFY(QFileInfo(result.archivePath).isDir());

	// Архив содержит старую конфигурацию вместе с лишними файлами.
	const QDir archive(result.archivePath);
	QCOMPARE(readFile(archive.filePath(QStringLiteral("bootstrap.yaml"))),
		QByteArray("version: \"1.0\"\n"));
	QVERIFY(QFileInfo::exists(archive.filePath(
		QStringLiteral("applications/legacy/main.yaml"))));
	QVERIFY(QFileInfo::exists(archive.filePath(QStringLiteral("extra.txt"))));
	QVERIFY(QFileInfo::exists(archive.filePath(QStringLiteral("assets/stale.txt"))));
	QVERIFY(QFileInfo::exists(archive.filePath(
		QStringLiteral("database_types/old_type.yaml"))));

	// Пользовательские данные в архив не попадают.
	QVERIFY(!QFileInfo::exists(archive.filePath(QStringLiteral("data"))));
	QVERIFY(!QFileInfo::exists(archive.filePath(QStringLiteral("users"))));
	QVERIFY(!QFileInfo::exists(archive.filePath(QStringLiteral("profiles"))));
	QVERIFY(!QFileInfo::exists(archive.filePath(QStringLiteral("backups"))));
	QVERIFY(!QFileInfo::exists(archive.filePath(QStringLiteral("tools"))));
	QVERIFY(!QFileInfo::exists(archive.filePath(QStringLiteral("databases.yaml"))));

	// Рабочая копия приведена к эталону: новые файлы на месте, лишние удалены.
	QCOMPARE(readFile(working.filePath(QStringLiteral("bootstrap.yaml"))),
		QByteArray("version: \"2.0\"\n"));
	QVERIFY(readFile(working.filePath(
		QStringLiteral("applications/base/main.yaml"))).contains("NewViewport"));
	QVERIFY(!QFileInfo::exists(working.filePath(
		QStringLiteral("applications/legacy/main.yaml"))));
	QVERIFY(!QFileInfo::exists(working.filePath(QStringLiteral("extra.txt"))));
	QVERIFY(!QFileInfo::exists(working.filePath(
		QStringLiteral("database_types/old_type.yaml"))));
	QVERIFY(!QFileInfo::exists(working.filePath(QStringLiteral("assets/stale.txt"))));

	// Пользовательские данные остались на месте.
	QCOMPARE(readFile(working.filePath(QStringLiteral("data/alpha.db"))),
		QByteArray("database\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("users/hash/user.txt"))),
		QByteArray("user\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("profiles/default/appearance.yaml"))),
		QByteArray("theme: dark\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("backups/alpha/backup.db"))),
		QByteArray("backup\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("tools/tool.exe"))),
		QByteArray("tool\n"));
	QCOMPARE(readFile(working.filePath(QStringLiteral("databases.yaml"))),
		QByteArray("items: []\n"));
}

void TestEngine::testConfigurationUpdater_RejectsInvalidDirectories() {
	QTemporaryDir referenceDirectory;
	QTemporaryDir workingDirectory;
	QVERIFY(referenceDirectory.isValid());
	QVERIFY(workingDirectory.isValid());

	QDir reference(referenceDirectory.path());
	QDir working(workingDirectory.path());
	QVERIFY(seedReference(reference));
	QVERIFY(seedWorking(working));

	// Совпадающие каталоги: hard reset не должен ничего удалять.
	{
		ConfigurationUpdater updater(working, working);
		const auto result = updater.apply(ConfigurationUpdater::Mode::HardReset);
		QVERIFY(!result.success);
		QVERIFY(result.error.contains(QStringLiteral("совпадают")));
		QVERIFY(QFileInfo::exists(working.filePath(QStringLiteral("extra.txt"))));
	}

	// Вложенные каталоги также запрещены.
	{
		const auto nested = working.filePath(QStringLiteral("nested"));
		ConfigurationUpdater updater(working, QDir(nested));
		const auto result = updater.apply(ConfigurationUpdater::Mode::CheckReset);
		QVERIFY(!result.success);
		QVERIFY(!result.error.isEmpty());
	}

	// Нет эталонного bootstrap.yaml.
	{
		QTemporaryDir emptyReference;
		QVERIFY(emptyReference.isValid());
		ConfigurationUpdater updater(QDir(emptyReference.path()), working);
		const auto result = updater.apply(ConfigurationUpdater::Mode::CheckReset);
		QVERIFY(!result.success);
		QVERIFY(result.error.contains(QStringLiteral("bootstrap.yaml")));
	}

	// Нет каталога эталонной конфигурации.
	{
		ConfigurationUpdater updater(QDir(working.filePath(QStringLiteral("missing"))), working);
		const auto result = updater.apply(ConfigurationUpdater::Mode::CheckReset);
		QVERIFY(!result.success);
		QVERIFY(!result.error.isEmpty());
	}
}
