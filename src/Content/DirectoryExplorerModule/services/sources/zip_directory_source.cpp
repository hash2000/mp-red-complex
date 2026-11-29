#include "Content/DirectoryExplorerModule/services/sources/zip_directory_source.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <zlib.h>

#include <algorithm>

namespace {

constexpr quint32 kLocalHeaderSignature = 0x04034b50;
constexpr quint32 kCentralHeaderSignature = 0x02014b50;
constexpr quint32 kEndOfCentralDirectorySignature = 0x06054b50;
constexpr quint16 kEncryptedFlag = 0x0001;
constexpr quint16 kUtf8Flag = 0x0800;
constexpr quint32 kZip64Marker = 0xFFFFFFFFu;

quint16 readLe16(const QByteArray& data, int offset) {
	if (offset < 0 || offset + 2 > data.size()) {
		return 0;
	}
	return static_cast<quint16>(static_cast<uchar>(data.at(offset))
		| (static_cast<quint16>(static_cast<uchar>(data.at(offset + 1))) << 8));
}

quint32 readLe32(const QByteArray& data, int offset) {
	if (offset < 0 || offset + 4 > data.size()) {
		return 0;
	}
	return static_cast<quint32>(static_cast<uchar>(data.at(offset)))
		| (static_cast<quint32>(static_cast<uchar>(data.at(offset + 1))) << 8)
		| (static_cast<quint32>(static_cast<uchar>(data.at(offset + 2))) << 16)
		| (static_cast<quint32>(static_cast<uchar>(data.at(offset + 3))) << 24);
}

QDateTime dosDateTime(quint16 date, quint16 time) {
	const int day = date & 0x1F;
	const int month = (date >> 5) & 0x0F;
	const int year = 1980 + ((date >> 9) & 0x7F);
	const int second = (time & 0x1F) * 2;
	const int minute = (time >> 5) & 0x3F;
	const int hour = (time >> 11) & 0x1F;

	const QDate d(year, qBound(1, month, 12), qBound(1, day, 31));
	const QTime t(qBound(0, hour, 23), qBound(0, minute, 59), qBound(0, second, 59));
	if (!d.isValid() || !t.isValid()) {
		return {};
	}

	return QDateTime(d, t);
}

QString decodeName(const QByteArray& rawName, quint16 flags) {
	if (flags & kUtf8Flag) {
		return QString::fromUtf8(rawName);
	}

	// Старые архивы хранят имя в локальной кодировке; на Windows это
	// обычно cp866/cp1251, поэтому локальная кодировка — разумный выбор.
	return QString::fromLocal8Bit(rawName);
}

QString normalizeEntryPath(QString path) {
	path.replace(QLatin1Char('\\'), QLatin1Char('/'));
	while (path.startsWith(QLatin1Char('/'))) {
		path.remove(0, 1);
	}
	while (path.endsWith(QLatin1Char('/'))) {
		path.chop(1);
	}
	return path;
}

QString innerKey(const DirectoryAddress& address) {
	QString inner = address.innerPath();
	while (inner.startsWith(QLatin1Char('/'))) {
		inner.remove(0, 1);
	}
	while (inner.endsWith(QLatin1Char('/'))) {
		inner.chop(1);
	}
	return inner;
}

struct ZipEntry {
	QString path;
	QString name;
	bool isDirectory = false;
	quint32 method = 0;
	quint32 crc = 0;
	quint32 compressedSize = 0;
	quint32 uncompressedSize = 0;
	quint32 localOffset = 0;
	quint16 flags = 0;
	QDateTime modified;
};

struct ZipArchive {
	QString path;
	qint64 size = 0;
	qint64 modified = 0;
	QList<ZipEntry> entries;
	QSet<QString> directories;
	QHash<QString, int> files;      // path -> index in entries
	QHash<QString, QDateTime> directoryDates;
};

QString zipTypeText(const QString& name, bool isDirectory) {
	if (isDirectory) {
		return QStringLiteral("Папка");
	}

	const QFileInfo info(name);
	const auto suffix = info.suffix();
	return suffix.isEmpty()
		? QStringLiteral("Файл")
		: QStringLiteral("Файл .%1").arg(suffix);
}

std::shared_ptr<ZipArchive> loadArchive(const QString& path, QString& error) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		error = QStringLiteral("Не удалось открыть архив «%1»: %2")
			.arg(path, file.errorString());
		return nullptr;
	}

	const qint64 fileSize = file.size();
	if (fileSize < 22) {
		error = QStringLiteral("Файл не является zip-архивом: %1").arg(path);
		return nullptr;
	}

	const qint64 tailSize = qMin<qint64>(fileSize, 22 + 65535);
	if (!file.seek(fileSize - tailSize)) {
		error = QStringLiteral("Не удалось прочитать архив «%1»").arg(path);
		return nullptr;
	}

	const auto tail = file.read(tailSize);
	int eocdInTail = -1;
	for (int i = tail.size() - 22; i >= 0; i--) {
		if (readLe32(tail, i) == kEndOfCentralDirectorySignature) {
			eocdInTail = i;
			break;
		}
	}

	if (eocdInTail < 0) {
		error = QStringLiteral("В архиве не найден центральный каталог: %1").arg(path);
		return nullptr;
	}

	const auto archive = std::make_shared<ZipArchive>();
	archive->path = path;
	archive->size = fileSize;
	archive->modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();

	const qint64 eocdOffset = fileSize - tailSize + eocdInTail;
	const quint16 diskNumber = readLe16(tail, eocdInTail + 4);
	const quint16 centralDisk = readLe16(tail, eocdInTail + 6);
	const quint16 entriesOnDisk = readLe16(tail, eocdInTail + 8);
	const quint16 totalEntries = readLe16(tail, eocdInTail + 10);
	const quint32 centralSize = readLe32(tail, eocdInTail + 12);
	const quint32 centralOffset = readLe32(tail, eocdInTail + 16);

	if (diskNumber != 0 || centralDisk != 0 || entriesOnDisk != totalEntries) {
		error = QStringLiteral("Многотомные zip-архивы не поддерживаются: %1").arg(path);
		return nullptr;
	}

	if (totalEntries == 0xFFFF || centralSize == kZip64Marker || centralOffset == kZip64Marker) {
		error = QStringLiteral("ZIP64 пока не поддерживается: %1").arg(path);
		return nullptr;
	}

	// Архив может быть дополнен исполняемым файлом: смещения в каталоге
	// считаются от начала zip-данных, поэтому корректируем их на сдвиг.
	const qint64 expectedEocd = static_cast<qint64>(centralOffset) + centralSize;
	qint64 shift = eocdOffset - expectedEocd;
	if (shift < 0) {
		shift = 0;
	}

	const qint64 centralStart = static_cast<qint64>(centralOffset) + shift;
	if (centralStart < 0 || centralSize > fileSize || centralStart + centralSize > fileSize) {
		error = QStringLiteral("Повреждён центральный каталог архива: %1").arg(path);
		return nullptr;
	}

	if (!file.seek(centralStart)) {
		error = QStringLiteral("Не удалось прочитать центральный каталог: %1").arg(path);
		return nullptr;
	}

	const auto central = file.read(centralSize);
	int offset = 0;
	for (quint32 i = 0; i < totalEntries; i++) {
		if (offset + 46 > central.size()
			|| readLe32(central, offset) != kCentralHeaderSignature) {
			error = QStringLiteral("Повреждена запись центрального каталога: %1").arg(path);
			return nullptr;
		}

		ZipEntry entry;
		entry.flags = readLe16(central, offset + 8);
		entry.method = readLe16(central, offset + 10);
		const quint16 time = readLe16(central, offset + 12);
		const quint16 date = readLe16(central, offset + 14);
		entry.crc = readLe32(central, offset + 16);
		entry.compressedSize = readLe32(central, offset + 20);
		entry.uncompressedSize = readLe32(central, offset + 24);
		const quint16 nameLength = readLe16(central, offset + 28);
		const quint16 extraLength = readLe16(central, offset + 30);
		const quint16 commentLength = readLe16(central, offset + 32);
		entry.localOffset = readLe32(central, offset + 42);

		if (entry.compressedSize == kZip64Marker || entry.uncompressedSize == kZip64Marker
			|| entry.localOffset == kZip64Marker) {
			error = QStringLiteral("ZIP64 пока не поддерживается: %1").arg(path);
			return nullptr;
		}

		const int nameOffset = offset + 46;
		const int nextOffset = nameOffset + nameLength + extraLength + commentLength;
		if (nextOffset > central.size()) {
			error = QStringLiteral("Повреждено имя записи архива: %1").arg(path);
			return nullptr;
		}

		const auto rawName = central.mid(nameOffset, nameLength);
		entry.path = normalizeEntryPath(decodeName(rawName, entry.flags));
		entry.isDirectory = rawName.endsWith('/') || rawName.endsWith('\\')
			|| (entry.path.isEmpty() && entry.uncompressedSize == 0);
		entry.modified = dosDateTime(date, time);
		entry.localOffset = static_cast<quint32>(entry.localOffset + shift);
		entry.name = entry.path.mid(entry.path.lastIndexOf(QLatin1Char('/')) + 1);

		if (entry.path.isEmpty()) {
			offset = nextOffset;
			continue;
		}

		if (entry.isDirectory) {
			archive->directories.insert(entry.path);
			if (entry.modified.isValid()) {
				archive->directoryDates.insert(entry.path, entry.modified);
			}
		}
		else {
			archive->files.insert(entry.path, archive->entries.size());
			archive->entries.append(entry);
		}

		offset = nextOffset;
	}

	// Неявные каталоги: архив может не хранить отдельные записи для папок.
	const auto files = archive->files.keys();
	for (const auto& file : files) {
		int slash = file.lastIndexOf(QLatin1Char('/'));
		while (slash > 0) {
			const auto directory = file.left(slash);
			archive->directories.insert(directory);
			slash = directory.lastIndexOf(QLatin1Char('/'));
		}
	}

	return archive;
}

QByteArray inflateRaw(const QByteArray& compressed, quint32 expectedSize, QString& error) {
	z_stream stream = {};
	stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(compressed.constData()));
	stream.avail_in = static_cast<uInt>(compressed.size());

	if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
		error = QStringLiteral("Не удалось инициализировать распаковку zip");
		return {};
	}

	QByteArray result;
	char buffer[64 * 1024];
	while (true) {
		stream.next_out = reinterpret_cast<Bytef*>(buffer);
		stream.avail_out = sizeof(buffer);

		const int status = inflate(&stream, Z_NO_FLUSH);
		result.append(buffer, static_cast<int>(sizeof(buffer) - stream.avail_out));

		if (status == Z_STREAM_END) {
			break;
		}
		if (status != Z_OK) {
			inflateEnd(&stream);
			error = QStringLiteral("Ошибка распаковки zip: %1").arg(status);
			return {};
		}
		if (stream.avail_in == 0 && stream.avail_out != 0) {
			inflateEnd(&stream);
			error = QStringLiteral("Данные zip-файла обрезаны");
			return {};
		}
	}

	inflateEnd(&stream);

	if (expectedSize > 0 && static_cast<quint32>(result.size()) != expectedSize) {
		error = QStringLiteral("Размер распакованных данных не совпадает с заголовком");
		return {};
	}

	return result;
}

} // namespace

class ZipDirectorySource::Private {
public:
	mutable QHash<QString, std::shared_ptr<ZipArchive>> cache;

	std::shared_ptr<ZipArchive> archive(const DirectoryAddress& address, QString& error) const {
		const auto path = address.archivePath();
		if (path.isEmpty()) {
			error = QStringLiteral("Адрес не указывает на zip-архив: %1")
				.arg(address.toString());
			return nullptr;
		}

		const QFileInfo info(path);
		if (!info.exists() || !info.isFile()) {
			error = QStringLiteral("Архив не найден: %1").arg(path);
			return nullptr;
		}

		const auto key = QStringLiteral("%1|%2|%3")
			.arg(path)
			.arg(info.size())
			.arg(info.lastModified().toMSecsSinceEpoch());

		const auto cached = cache.constFind(key);
		if (cached != cache.constEnd()) {
			return cached.value();
		}

		auto loaded = loadArchive(path, error);
		if (!loaded) {
			return nullptr;
		}

		cache.clear();
		cache.insert(key, loaded);
		return loaded;
	}

	DirectoryEntry makeEntry(const DirectoryAddress& directory, const QString& name,
		bool isDirectory, const ZipEntry* entry = nullptr) const {
		DirectoryEntry result;
		result.name = name;
		result.address = directory.child(name);
		result.isDirectory = isDirectory;
		if (entry) {
			result.size = isDirectory ? 0 : entry->uncompressedSize;
			result.modified = entry->modified;
		}

		result.type = zipTypeText(name, isDirectory);
		result.isHidden = name.startsWith(QLatin1Char('.'));

		QStringList attributes;
		if (isDirectory) {
			attributes.append(QStringLiteral("D"));
		}
		if (result.isHidden) {
			attributes.append(QStringLiteral("H"));
		}
		result.attributes = attributes;
		return result;
	}
};

ZipDirectorySource::ZipDirectorySource()
	: d(std::make_unique<Private>()) {
}

ZipDirectorySource::~ZipDirectorySource() = default;

QString ZipDirectorySource::scheme() const {
	return QStringLiteral("zip");
}

bool ZipDirectorySource::canHandle(const DirectoryAddress& address) const {
	return address.scheme() == DirectoryAddress::Scheme::Zip;
}

DirectoryEntryList ZipDirectorySource::list(const DirectoryAddress& directory,
	QString& error) const {
	error.clear();
	const auto archive = d->archive(directory, error);
	if (!archive) {
		return {};
	}

	const auto inner = innerKey(directory);
	if (archive->files.contains(inner)) {
		error = QStringLiteral("Это файл, а не каталог: %1").arg(directory.displayPath());
		return {};
	}
	if (!inner.isEmpty() && !archive->directories.contains(inner)) {
		error = QStringLiteral("Каталог не найден в архиве: %1").arg(directory.displayPath());
		return {};
	}

	const QString prefix = inner.isEmpty() ? QString() : inner + QLatin1Char('/');
	DirectoryEntryList entries;

	const auto directories = archive->directories.values();
	for (const auto& path : directories) {
		if (!path.startsWith(prefix)) {
			continue;
		}

		const auto tail = path.mid(prefix.size());
		if (tail.isEmpty() || tail.contains(QLatin1Char('/'))) {
			continue;
		}

		entries.append(d->makeEntry(directory, tail, true));
	}

	for (const auto& path : archive->files.keys()) {
		if (!path.startsWith(prefix)) {
			continue;
		}

		const auto tail = path.mid(prefix.size());
		if (tail.isEmpty() || tail.contains(QLatin1Char('/'))) {
			continue;
		}

		const auto index = archive->files.value(path, -1);
		const ZipEntry* entry = index >= 0 && index < archive->entries.size()
			? &archive->entries.at(index)
			: nullptr;
		entries.append(d->makeEntry(directory, tail, false, entry));
	}

	return entries;
}

std::optional<DirectoryEntry> ZipDirectorySource::stat(const DirectoryAddress& address,
	QString& error) const {
	error.clear();
	const auto archive = d->archive(address, error);
	if (!archive) {
		return std::nullopt;
	}

	const auto inner = innerKey(address);
	if (inner.isEmpty()) {
		DirectoryEntry root;
		root.name = QFileInfo(archive->path).fileName();
		root.address = address;
		root.isDirectory = true;
		root.type = QStringLiteral("Zip-архив");
		root.size = archive->size;
		root.modified = QFileInfo(archive->path).lastModified();
		return root;
	}

	if (archive->files.contains(inner)) {
		const auto index = archive->files.value(inner);
		const auto& entry = archive->entries.at(index);
		DirectoryEntry result;
		result.name = entry.name;
		result.address = address;
		result.isDirectory = false;
		result.size = entry.uncompressedSize;
		result.modified = entry.modified;
		result.type = zipTypeText(entry.name, false);
		result.isHidden = entry.name.startsWith(QLatin1Char('.'));
		if (result.isHidden) {
			result.attributes.append(QStringLiteral("H"));
		}
		return result;
	}

	if (archive->directories.contains(inner)) {
		DirectoryEntry result;
		result.name = inner.mid(inner.lastIndexOf(QLatin1Char('/')) + 1);
		result.address = address;
		result.isDirectory = true;
		result.modified = archive->directoryDates.value(inner);
		result.type = QStringLiteral("Папка");
		result.attributes = { QStringLiteral("D") };
		return result;
	}

	error = QStringLiteral("Элемент не найден в архиве: %1").arg(address.displayPath());
	return std::nullopt;
}

QByteArray ZipDirectorySource::readFile(const DirectoryAddress& file,
	QString& error) const {
	error.clear();
	const auto archive = d->archive(file, error);
	if (!archive) {
		return {};
	}

	const auto inner = innerKey(file);
	if (!archive->files.contains(inner)) {
		error = QStringLiteral("Файл не найден в архиве: %1").arg(file.displayPath());
		return {};
	}

	const auto& entry = archive->entries.at(archive->files.value(inner));
	if (entry.flags & kEncryptedFlag) {
		error = QStringLiteral("Зашифрованные zip-файлы не поддерживаются: %1")
			.arg(file.displayPath());
		return {};
	}

	QFile archiveFile(archive->path);
	if (!archiveFile.open(QIODevice::ReadOnly)) {
		error = QStringLiteral("Не удалось открыть архив «%1»: %2")
			.arg(archive->path, archiveFile.errorString());
		return {};
	}

	if (!archiveFile.seek(entry.localOffset)) {
		error = QStringLiteral("Не удалось прочитать локальный заголовок: %1")
			.arg(file.displayPath());
		return {};
	}

	const auto localHeader = archiveFile.read(30);
	if (localHeader.size() < 30
		|| readLe32(localHeader, 0) != kLocalHeaderSignature) {
		error = QStringLiteral("Повреждён локальный заголовок: %1")
			.arg(file.displayPath());
		return {};
	}

	const quint16 nameLength = readLe16(localHeader, 26);
	const quint16 extraLength = readLe16(localHeader, 28);
	const qint64 dataOffset = entry.localOffset + 30 + nameLength + extraLength;
	if (!archiveFile.seek(dataOffset)) {
		error = QStringLiteral("Не удалось прочитать данные файла: %1")
			.arg(file.displayPath());
		return {};
	}

	const auto compressed = archiveFile.read(entry.compressedSize);
	if (compressed.size() != static_cast<int>(entry.compressedSize)) {
		error = QStringLiteral("Данные файла обрезаны: %1").arg(file.displayPath());
		return {};
	}

	QByteArray result;
	if (entry.method == 0) {
		result = compressed;
	}
	else if (entry.method == 8) {
		result = inflateRaw(compressed, entry.uncompressedSize, error);
		if (!error.isEmpty()) {
			return {};
		}
	}
	else {
		error = QStringLiteral("Метод сжатия zip не поддерживается: %1")
			.arg(entry.method);
		return {};
	}

	const auto crc = crc32(0, reinterpret_cast<const Bytef*>(result.constData()),
		static_cast<uInt>(result.size()));
	if (entry.crc != 0 && static_cast<quint32>(crc) != entry.crc) {
		error = QStringLiteral("Контрольная сумма zip-файла не совпадает: %1")
			.arg(file.displayPath());
		return {};
	}

	return result;
}

bool ZipDirectorySource::writeFile(const DirectoryAddress& file, const QByteArray& data,
	QString& error) {
	Q_UNUSED(file);
	Q_UNUSED(data);
	error = QStringLiteral("Zip-архив открыт только для чтения");
	return false;
}

bool ZipDirectorySource::createDirectory(const DirectoryAddress& directory, QString& error) {
	Q_UNUSED(directory);
	error = QStringLiteral("Zip-архив открыт только для чтения");
	return false;
}

bool ZipDirectorySource::remove(const DirectoryAddress& address, QString& error) {
	Q_UNUSED(address);
	error = QStringLiteral("Zip-архив открыт только для чтения");
	return false;
}

bool ZipDirectorySource::rename(const DirectoryAddress& address, const QString& newName,
	QString& error) {
	Q_UNUSED(address);
	Q_UNUSED(newName);
	error = QStringLiteral("Zip-архив открыт только для чтения");
	return false;
}

bool ZipDirectorySource::isWritable(const DirectoryAddress& directory) const {
	Q_UNUSED(directory);
	return false;
}
