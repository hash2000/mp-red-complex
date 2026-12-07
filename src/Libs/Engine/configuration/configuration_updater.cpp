#include "Libs/Engine/configuration/configuration_updater.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>

#include <utility>

namespace {

constexpr qint64 kCopyChunkSize = 1024 * 1024;

QString normalizedPath(const QString& path) {
	return QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath()));
}

/// true, если path совпадает с directory или лежит внутри неё.
bool isSameOrInside(const QString& path, const QString& directory) {
	const auto fullPath = normalizedPath(path);
	const auto fullDirectory = normalizedPath(directory);
	if (fullPath.compare(fullDirectory, Qt::CaseInsensitive) == 0) {
		return true;
	}

	auto prefix = fullDirectory;
	if (!prefix.endsWith(QLatin1Char('/'))) {
		prefix += QLatin1Char('/');
	}

	return fullPath.startsWith(prefix, Qt::CaseInsensitive);
}

QFileInfoList directoryEntries(const QDir& directory) {
	return directory.entryInfoList(
		QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
		QDir::Name | QDir::DirsFirst);
}

bool isPreserved(const QString& name) {
	for (const auto& entry : ConfigurationUpdater::preservedEntries()) {
		if (name.compare(entry, Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

bool copyFileContents(const QString& sourcePath, const QString& targetPath, QString& error) {
	QFile source(sourcePath);
	if (!source.open(QIODevice::ReadOnly)) {
		error = QStringLiteral("Не удалось открыть «%1»: %2")
			.arg(sourcePath, source.errorString());
		return false;
	}

	QSaveFile target(targetPath);
	target.setDirectWriteFallback(false);
	if (!target.open(QIODevice::WriteOnly)) {
		error = QStringLiteral("Не удалось записать «%1»: %2")
			.arg(targetPath, target.errorString());
		return false;
	}

	while (!source.atEnd()) {
		const auto chunk = source.read(kCopyChunkSize);
		if (chunk.isEmpty() && source.error() != QFileDevice::NoError) {
			error = QStringLiteral("Не удалось прочитать «%1»: %2")
				.arg(sourcePath, source.errorString());
			return false;
		}
		if (chunk.isEmpty()) {
			continue;
		}
		if (target.write(chunk) != chunk.size()) {
			error = QStringLiteral("Не удалось записать «%1»: %2")
				.arg(targetPath, target.errorString());
			return false;
		}
	}

	if (source.error() != QFileDevice::NoError) {
		error = QStringLiteral("Не удалось прочитать «%1»: %2")
			.arg(sourcePath, source.errorString());
		return false;
	}

	if (!target.commit()) {
		error = QStringLiteral("Не удалось сохранить «%1»: %2")
			.arg(targetPath, target.errorString());
		return false;
	}

	return true;
}

bool removeEntry(const QString& path, int& removedEntries, QString& error) {
	const QFileInfo info(path);
	if (info.isDir() && !info.isSymLink()) {
		QDir directory(path);
		for (const auto& entry : directoryEntries(directory)) {
			if (!removeEntry(entry.absoluteFilePath(), removedEntries, error)) {
				return false;
			}
		}

		if (!QDir().rmdir(path)) {
			error = QStringLiteral("Не удалось удалить каталог «%1»").arg(path);
			return false;
		}
	}
	else if (!QFile::remove(path)) {
		error = QStringLiteral("Не удалось удалить «%1»").arg(path);
		return false;
	}

	removedEntries++;
	return true;
}

/// Копирование дерева без удаления лишнего: используется архивом и check reset.
/// typeConflicts — разрешено ли заменить запись другого типа (файл вместо
/// каталога и наоборот). Для check reset конфликт считается ошибкой, потому
/// что операция обещает ничего не удалять.
bool copyTree(const QDir& source, const QDir& target, bool topLevel,
	bool replaceTypeConflicts, int& copiedFiles, int& removedEntries, QString& error) {
	if (!target.exists() && !QDir().mkpath(target.absolutePath())) {
		error = QStringLiteral("Не удалось создать каталог «%1»").arg(target.absolutePath());
		return false;
	}

	for (const auto& entry : directoryEntries(source)) {
		const auto name = entry.fileName();
		if (topLevel && isPreserved(name)) {
			continue;
		}

		const auto targetPath = target.filePath(name);
		const QFileInfo targetInfo(targetPath);
		const bool targetIsDirectory = targetInfo.isDir() && !targetInfo.isSymLink();

		if (entry.isDir() && !entry.isSymLink()) {
			if (targetInfo.exists() && !targetIsDirectory) {
				if (!replaceTypeConflicts) {
					error = QStringLiteral("Конфликт типов: «%1» — файл, а в эталонной "
						"конфигурации это каталог").arg(targetPath);
					return false;
				}
				if (!removeEntry(targetPath, removedEntries, error)) {
					return false;
				}
			}

			if (!copyTree(QDir(entry.absoluteFilePath()), QDir(targetPath), false,
				replaceTypeConflicts, copiedFiles, removedEntries, error)) {
				return false;
			}
		}
		else {
			if (targetIsDirectory) {
				if (!replaceTypeConflicts) {
					error = QStringLiteral("Конфликт типов: «%1» — каталог, а в эталонной "
						"конфигурации это файл").arg(targetPath);
					return false;
				}
				if (!removeEntry(targetPath, removedEntries, error)) {
					return false;
				}
			}

			if (!copyFileContents(entry.absoluteFilePath(), targetPath, error)) {
				return false;
			}
			copiedFiles++;
		}
	}

	return true;
}

/// Приведение каталога к эталону: копирует и перезаписывает файлы эталона,
/// затем удаляет всё, чего в эталоне нет. Верхний уровень пропускает
/// пользовательские каталоги и файлы.
bool syncTree(const QDir& source, const QDir& target, bool topLevel,
	int& copiedFiles, int& removedEntries, QString& error) {
	if (!target.exists() && !QDir().mkpath(target.absolutePath())) {
		error = QStringLiteral("Не удалось создать каталог «%1»").arg(target.absolutePath());
		return false;
	}

	QSet<QString> sourceNames;
	for (const auto& entry : directoryEntries(source)) {
		const auto name = entry.fileName();
		sourceNames.insert(name.toLower());

		if (topLevel && isPreserved(name)) {
			continue;
		}

		const auto targetPath = target.filePath(name);
		const QFileInfo targetInfo(targetPath);
		const bool targetIsDirectory = targetInfo.isDir() && !targetInfo.isSymLink();

		if (entry.isDir() && !entry.isSymLink()) {
			if (targetInfo.exists() && !targetIsDirectory) {
				if (!removeEntry(targetPath, removedEntries, error)) {
					return false;
				}
			}

			if (!syncTree(QDir(entry.absoluteFilePath()), QDir(targetPath), false,
				copiedFiles, removedEntries, error)) {
				return false;
			}
		}
		else {
			if (targetIsDirectory) {
				if (!removeEntry(targetPath, removedEntries, error)) {
					return false;
				}
			}

			if (!copyFileContents(entry.absoluteFilePath(), targetPath, error)) {
				return false;
			}
			copiedFiles++;
		}
	}

	for (const auto& entry : directoryEntries(target)) {
		const auto name = entry.fileName();
		if (sourceNames.contains(name.toLower())) {
			continue;
		}
		if (topLevel && isPreserved(name)) {
			continue;
		}

		if (!removeEntry(entry.absoluteFilePath(), removedEntries, error)) {
			return false;
		}
	}

	return true;
}

} // namespace

class ConfigurationUpdater::Private {
public:
	Private(QDir reference, QDir working)
		: reference(std::move(reference))
		, working(std::move(working)) {
	}

	QDir reference;
	QDir working;

	Result apply(Mode mode) const;
	bool validate(Result& result) const;
	QString createArchivePath(Result& result) const;
};

QStringList ConfigurationUpdater::preservedEntries() {
	return {
		QStringLiteral("data"),
		QStringLiteral("users"),
		QStringLiteral("profiles"),
		QStringLiteral("backups"),
		QStringLiteral("tools"),
		QStringLiteral("databases.yaml"),
	};
}

ConfigurationUpdater::ConfigurationUpdater(const QDir& reference, const QDir& working)
	: d(std::make_unique<Private>(reference, working)) {
}

ConfigurationUpdater::~ConfigurationUpdater() = default;

bool ConfigurationUpdater::Private::validate(Result& result) const {
	if (reference.path().isEmpty()) {
		result.error = QStringLiteral("Не задан каталог эталонной конфигурации.");
		return false;
	}
	if (working.path().isEmpty()) {
		result.error = QStringLiteral("Не задан каталог рабочей конфигурации.");
		return false;
	}

	result.referencePath = normalizedPath(reference.absolutePath());
	result.workingPath = normalizedPath(working.absolutePath());

	if (!reference.exists()) {
		result.error = QStringLiteral("Каталог эталонной конфигурации не найден: «%1»")
			.arg(result.referencePath);
		return false;
	}

	if (QDir::cleanPath(reference.absolutePath()) == QDir::rootPath()) {
		result.error = QStringLiteral("Эталонной конфигурацией не может быть корень диска.");
		return false;
	}

	if (!QFileInfo(reference.filePath(QStringLiteral("bootstrap.yaml"))).isFile()) {
		result.error = QStringLiteral("В эталонной конфигурации нет bootstrap.yaml: «%1»")
			.arg(result.referencePath);
		return false;
	}

	if (QDir::cleanPath(working.absolutePath()) == QDir::rootPath()) {
		result.error = QStringLiteral("Рабочей конфигурацией не может быть корень диска.");
		return false;
	}

	if (isSameOrInside(result.referencePath, result.workingPath)
		|| isSameOrInside(result.workingPath, result.referencePath)) {
		result.error = QStringLiteral(
			"Каталоги эталонной и рабочей конфигурации совпадают или вложены друг в друга: "
			"«%1» и «%2».").arg(result.referencePath, result.workingPath);
		return false;
	}

	if (!working.exists() && !QDir().mkpath(working.absolutePath())) {
		result.error = QStringLiteral("Не удалось создать каталог рабочей конфигурации: «%1»")
			.arg(result.workingPath);
		return false;
	}

	result.workingPath = normalizedPath(working.absolutePath());

	return true;
}

QString ConfigurationUpdater::Private::createArchivePath(Result& result) const {
	QDir archiveRoot(working.filePath(QStringLiteral("backups/configuration")));
	if (!QDir().mkpath(archiveRoot.absolutePath())) {
		result.error = QStringLiteral("Не удалось создать каталог архива: «%1»")
			.arg(archiveRoot.absolutePath());
		return { };
	}

	const auto stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
	QString name = stamp;
	for (int index = 1; QFileInfo::exists(archiveRoot.filePath(name)); index++) {
		name = QStringLiteral("%1-%2").arg(stamp).arg(index);
	}

	return archiveRoot.filePath(name);
}

ConfigurationUpdater::Result ConfigurationUpdater::Private::apply(Mode mode) const {
	Result result;
	result.mode = mode;
	if (!validate(result)) {
		return result;
	}

	if (mode == Mode::CheckReset) {
		if (!copyTree(reference, working, true, false,
			result.copiedFiles, result.removedEntries, result.error)) {
			return result;
		}

		result.success = true;
		return result;
	}

	result.archivePath = createArchivePath(result);
	if (result.archivePath.isEmpty()) {
		return result;
	}

	QDir archiveDirectory(result.archivePath);
	if (!QDir().mkpath(archiveDirectory.absolutePath())) {
		result.error = QStringLiteral("Не удалось создать каталог архива: «%1»")
			.arg(archiveDirectory.absolutePath());
		return result;
	}

	if (!copyTree(working, archiveDirectory, true, true,
		result.archivedFiles, result.removedEntries, result.error)) {
		return result;
	}

	if (!syncTree(reference, working, true,
		result.copiedFiles, result.removedEntries, result.error)) {
		return result;
	}

	result.success = true;
	return result;
}

QString ConfigurationUpdater::Result::description() const {
	if (!success) {
		if (error.isEmpty()) {
			return QStringLiteral("Не удалось обновить конфигурацию.");
		}
		return QStringLiteral("Не удалось обновить конфигурацию: %1").arg(error);
	}

	QString text = mode == Mode::HardReset
		? QStringLiteral("Полное обновление конфигурации выполнено.")
		: QStringLiteral("Обновление конфигурации выполнено.");
	text += QStringLiteral("\nЭталонная конфигурация: %1").arg(referencePath);
	text += QStringLiteral("\nРабочая копия: %1").arg(workingPath);

	if (!archivePath.isEmpty()) {
		text += QStringLiteral("\nАрхив текущей конфигурации: %1").arg(archivePath);
		text += QStringLiteral("\nВ архив сохранено файлов: %1").arg(archivedFiles);
	}

	text += QStringLiteral("\nСкопировано файлов: %1").arg(copiedFiles);
	if (mode == Mode::HardReset) {
		text += QStringLiteral("\nУдалено лишних записей: %1").arg(removedEntries);
		text += QStringLiteral("\nВерсии не сравнивались.");
	}
	else {
		text += QStringLiteral("\nЛишние файлы не удалялись.");
	}

	return text;
}

ConfigurationUpdater::Result ConfigurationUpdater::apply(Mode mode) const {
	return d->apply(mode);
}
