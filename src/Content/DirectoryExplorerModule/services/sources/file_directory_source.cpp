#include "Content/DirectoryExplorerModule/services/sources/file_directory_source.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

namespace {

const QString kNotFound = QStringLiteral("Элемент не найден: %1");
const QString kAccessDenied = QStringLiteral("Нет доступа: %1");

} // namespace

QString FileDirectorySource::scheme() const {
	return QStringLiteral("file");
}

bool FileDirectorySource::canHandle(const DirectoryAddress& address) const {
	return address.scheme() == DirectoryAddress::Scheme::File
		|| address.scheme() == DirectoryAddress::Scheme::Lan;
}

bool FileDirectorySource::hasLocalPath(const DirectoryAddress& address, QString& error) {
	// file:/// — это не путь к каталогу, а корень списка дисков; его
	// nativePath() пуст, но list()/stat() умеют с ним работать.
	if (address.isDriveRoot()) {
		return true;
	}

	if (!address.isValid() || !address.nativePath().isEmpty()) {
		return true;
	}

	error = QStringLiteral("Адрес не указывает на каталог: %1")
		.arg(address.toString());
	return false;
}

QString FileDirectorySource::typeText(const QFileInfo& info) {
	if (info.isDir()) {
		return QStringLiteral("Папка");
	}

	const auto suffix = info.suffix();
	return suffix.isEmpty()
		? QStringLiteral("Файл")
		: QStringLiteral("Файл .%1").arg(suffix);
}

QStringList FileDirectorySource::attributesOf(const QFileInfo& info) {
	QStringList attributes;
	if (info.isDir()) {
		attributes.append(QStringLiteral("D"));
	}
	if (info.isHidden()) {
		attributes.append(QStringLiteral("H"));
	}
	if (!info.isWritable()) {
		attributes.append(QStringLiteral("R"));
	}
	if (!info.isDir() && info.isExecutable()) {
		attributes.append(QStringLiteral("X"));
	}
	if (info.isSymLink()) {
		attributes.append(QStringLiteral("L"));
	}

	return attributes;
}

DirectoryEntry FileDirectorySource::makeEntry(const DirectoryAddress& directory,
	const QFileInfo& info) {
	DirectoryEntry entry;
	entry.name = info.fileName();
	entry.address = directory.child(entry.name);
	entry.isDirectory = info.isDir();
	entry.size = entry.isDirectory ? 0 : info.size();
	entry.modified = info.lastModified();
	entry.type = typeText(info);
	entry.attributes = attributesOf(info);
	entry.isHidden = info.isHidden() || info.fileName().startsWith(QLatin1Char('.'));
	entry.isReadOnly = !info.isWritable();
	entry.isExecutable = info.isExecutable();
	entry.isSymLink = info.isSymLink();
	return entry;
}

DirectoryEntryList FileDirectorySource::list(const DirectoryAddress& directory,
	QString& error) const {
	DirectoryEntryList entries;
	if (!hasLocalPath(directory, error)) {
		return entries;
	}

	if (directory.isDriveRoot()) {
#ifdef Q_OS_WIN
		const auto drives = QDir::drives();
		for (const auto& drive : drives) {
			const auto path = drive.absolutePath();
			DirectoryEntry entry;
			entry.name = path.left(2);
			entry.address = DirectoryAddress::fromLocalPath(path);
			entry.isDirectory = true;
			entry.type = QStringLiteral("Диск");
			entry.attributes = { QStringLiteral("D") };

			const QStorageInfo storage(path);
			if (storage.isValid()) {
				const auto label = storage.displayName();
				if (!label.isEmpty()) {
					entry.type = QStringLiteral("Диск «%1»").arg(label);
				}
			}

			entries.append(entry);
		}
		return entries;
#else
		const QDir root(QStringLiteral("/"));
		const auto infos = root.entryInfoList(
			QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
			QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
		for (const auto& info : infos) {
			entries.append(makeEntry(directory, info));
		}
		return entries;
#endif
	}

	const QDir dir(directory.nativePath());
	if (!dir.exists()) {
		error = kNotFound.arg(directory.displayPath());
		return entries;
	}

	const auto infos = dir.entryInfoList(
		QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
		QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
	for (const auto& info : infos) {
		entries.append(makeEntry(directory, info));
	}

	return entries;
}

std::optional<DirectoryEntry> FileDirectorySource::stat(const DirectoryAddress& address,
	QString& error) const {
	if (!hasLocalPath(address, error)) {
		return std::nullopt;
	}

	if (address.isDriveRoot()) {
		DirectoryEntry entry;
		entry.name = QStringLiteral("/");
		entry.address = address;
		entry.isDirectory = true;
		entry.type = QStringLiteral("Компьютер");
		return entry;
	}

	const QFileInfo info(address.nativePath());
	if (!info.exists()) {
		error = kNotFound.arg(address.displayPath());
		return std::nullopt;
	}

	const auto parent = address.parent();
	DirectoryEntry entry = makeEntry(parent.value_or(address), info);
	entry.address = address;
	return entry;
}

QByteArray FileDirectorySource::readFile(const DirectoryAddress& file, QString& error) const {
	if (!hasLocalPath(file, error)) {
		return {};
	}

	QFile source(file.nativePath());
	if (!source.open(QIODevice::ReadOnly)) {
		error = QStringLiteral("Не удалось открыть файл «%1»: %2")
			.arg(file.displayPath(), source.errorString());
		return {};
	}

	return source.readAll();
}

bool FileDirectorySource::writeFile(const DirectoryAddress& file, const QByteArray& data,
	QString& error) {
	if (!hasLocalPath(file, error)) {
		return false;
	}

	QFile target(file.nativePath());
	if (!target.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		error = QStringLiteral("Не удалось записать файл «%1»: %2")
			.arg(file.displayPath(), target.errorString());
		return false;
	}

	if (target.write(data) != data.size()) {
		error = QStringLiteral("Не удалось записать файл «%1»: %2")
			.arg(file.displayPath(), target.errorString());
		return false;
	}

	return true;
}

bool FileDirectorySource::createDirectory(const DirectoryAddress& directory, QString& error) {
	if (!hasLocalPath(directory, error)) {
		return false;
	}

	const QDir dir;
	if (dir.exists(directory.nativePath())) {
		return true;
	}

	if (!dir.mkpath(directory.nativePath())) {
		error = QStringLiteral("Не удалось создать каталог «%1»")
			.arg(directory.displayPath());
		return false;
	}

	return true;
}

bool FileDirectorySource::remove(const DirectoryAddress& address, QString& error) {
	if (!hasLocalPath(address, error)) {
		return false;
	}

	const auto path = address.nativePath();
	if (path.isEmpty()) {
		error = QStringLiteral("Нельзя удалить корень списка дисков");
		return false;
	}

	if (address.isDriveRoot() || QDir(path).isRoot()) {
		error = QStringLiteral("Нельзя удалить корень тома: %1")
			.arg(address.displayPath());
		return false;
	}

	const QFileInfo info(path);
	if (!info.exists()) {
		error = kNotFound.arg(address.displayPath());
		return false;
	}

	// Символическую ссылку удаляем как ссылку, а не как каталог: иначе
	// removeRecursively удалил бы содержимое её цели.
	if (info.isSymLink()) {
		if (!QFile::remove(path)) {
			error = QStringLiteral("Не удалось удалить ссылку «%1»")
				.arg(address.displayPath());
			return false;
		}
		return true;
	}

	if (info.isDir()) {
		if (!QDir(path).removeRecursively()) {
			error = QStringLiteral("Не удалось удалить каталог «%1»")
				.arg(address.displayPath());
			return false;
		}
		return true;
	}

	if (!QFile::remove(path)) {
		error = QStringLiteral("Не удалось удалить файл «%1»")
			.arg(address.displayPath());
		return false;
	}

	return true;
}

bool FileDirectorySource::rename(const DirectoryAddress& address, const QString& newName,
	QString& error) {
	if (newName.contains(QLatin1Char('/')) || newName.contains(QLatin1Char('\\'))
		|| newName == QLatin1String(".") || newName == QLatin1String("..")
		|| newName.trimmed().isEmpty()) {
		error = QStringLiteral("Недопустимое имя: «%1»").arg(newName);
		return false;
	}

	const auto parent = address.parent();
	if (!parent) {
		error = QStringLiteral("Нельзя переименовать корневой элемент");
		return false;
	}

	const auto target = parent->child(newName);
	if (target == address) {
		return true;
	}

	if (QFileInfo::exists(target.nativePath())) {
		error = QStringLiteral("Элемент «%1» уже существует").arg(newName);
		return false;
	}

	if (!QDir().rename(address.nativePath(), target.nativePath())) {
		error = QStringLiteral("Не удалось переименовать «%1»")
			.arg(address.displayPath());
		return false;
	}

	return true;
}

bool FileDirectorySource::isWritable(const DirectoryAddress& directory) const {
	if (!directory.isValid() || directory.nativePath().isEmpty()) {
		return false;
	}

	const QFileInfo info(directory.nativePath());
	return info.isDir() && info.isWritable();
}

bool FileDirectorySource::copyRecursive(const DirectoryAddress& from,
	const DirectoryAddress& to, QString& error) {
	if (!hasLocalPath(from, error) || !hasLocalPath(to, error)) {
		return true;
	}

	const QFileInfo source(from.nativePath());
	if (!source.exists()) {
		error = kNotFound.arg(from.displayPath());
		return true;
	}

	if (source.isDir()) {
		if (!QDir().mkpath(to.nativePath())) {
			error = QStringLiteral("Не удалось создать каталог «%1»")
				.arg(to.displayPath());
			return true;
		}

		const QDir dir(from.nativePath());
		const auto infos = dir.entryInfoList(
			QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
			QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
		for (const auto& info : infos) {
			copyRecursive(from.child(info.fileName()), to.child(info.fileName()), error);
			if (!error.isEmpty()) {
				return true;
			}
		}

		return true;
	}

	if (!QFile::copy(from.nativePath(), to.nativePath())) {
		error = QStringLiteral("Не удалось скопировать «%1» в «%2»")
			.arg(from.displayPath(), to.displayPath());
	}

	return true;
}
