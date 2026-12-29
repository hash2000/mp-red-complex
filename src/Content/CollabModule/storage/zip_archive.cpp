#include "Content/CollabModule/storage/zip_archive.h"

#include <QDataStream>
#include <QDateTime>
#include <QFile>
#include <QIODevice>
#include <QMap>

#include <zlib.h>

namespace {

constexpr quint32 kLocalHeaderSig = 0x04034b50;
constexpr quint32 kCentralHeaderSig = 0x02014b50;
constexpr quint32 kEndRecordSig = 0x06054b50;
constexpr quint16 kUtf8Flag = 0x0800;
constexpr int kMaxEntries = 10000;
constexpr qint64 kMaxEntryBytes = 256LL * 1024 * 1024;
constexpr qint64 kMaxTotalBytes = 512LL * 1024 * 1024;

void setError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

quint32 crcOf(const QByteArray& data) {
	uLong crc = crc32(0L, Z_NULL, 0);
	if (!data.isEmpty()) {
		crc = crc32(crc, reinterpret_cast<const Bytef*>(data.constData()),
			static_cast<uInt>(data.size()));
	}
	return static_cast<quint32>(crc);
}

void dosDateTime(quint16* date, quint16* time) {
	const QDateTime now = QDateTime::currentDateTime();
	const QDate d = now.date();
	const QTime t = now.time();
	*date = static_cast<quint16>(((d.year() - 1980) & 0x7f) << 9
		| (d.month() & 0x0f) << 5 | (d.day() & 0x1f));
	*time = static_cast<quint16>((t.hour() & 0x1f) << 11
		| (t.minute() & 0x3f) << 5 | ((t.second() / 2) & 0x1f));
}

quint16 readLe16(const QByteArray& data, qsizetype offset) {
	const auto* p = reinterpret_cast<const uchar*>(data.constData() + offset);
	return static_cast<quint16>(p[0] | (p[1] << 8));
}

quint32 readLe32(const QByteArray& data, qsizetype offset) {
	const auto* p = reinterpret_cast<const uchar*>(data.constData() + offset);
	return static_cast<quint32>(p[0]) | (static_cast<quint32>(p[1]) << 8)
		| (static_cast<quint32>(p[2]) << 16) | (static_cast<quint32>(p[3]) << 24);
}

bool inflateRaw(const QByteArray& compressed, qint64 expectedSize,
	QByteArray* out, QString* error) {
	if (expectedSize < 0 || expectedSize > kMaxEntryBytes) {
		setError(error, QStringLiteral("Слишком большой размер записи архива."));
		return false;
	}
	QByteArray buffer;
	buffer.resize(static_cast<int>(expectedSize) + 1);
	z_stream stream{};
	stream.next_in = reinterpret_cast<Bytef*>(
		const_cast<char*>(compressed.constData()));
	stream.avail_in = static_cast<uInt>(compressed.size());
	stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
	stream.avail_out = static_cast<uInt>(buffer.size());
	if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
		setError(error, QStringLiteral("Не удалось инициализировать zlib."));
		return false;
	}
	const int status = inflate(&stream, Z_FINISH);
	const qsizetype produced = static_cast<qsizetype>(stream.total_out);
	inflateEnd(&stream);
	if (status != Z_STREAM_END || produced != expectedSize) {
		setError(error, QStringLiteral("Повреждена запись архива (deflate)."));
		return false;
	}
	buffer.truncate(static_cast<int>(produced));
	*out = buffer;
	return true;
}

} // namespace

bool ZipArchive::write(const QString& filePath, const QVector<Entry>& entries,
	QString* error) {
	if (entries.size() > kMaxEntries) {
		setError(error, QStringLiteral("Слишком много файлов в архиве."));
		return false;
	}
	QFile file(filePath);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		setError(error, QStringLiteral("Не удалось записать архив: %1").arg(file.errorString()));
		return false;
	}

	quint16 date = 0;
	quint16 time = 0;
	dosDateTime(&date, &time);

	struct CentralRecord {
		QString name;
		quint32 crc = 0;
		quint32 size = 0;
		quint32 offset = 0;
	};
	QVector<CentralRecord> central;
	central.reserve(entries.size());

	qsizetype position = 0;
	for (const auto& entry : entries) {
		const QByteArray name = entry.name.toUtf8();
		const quint32 crc = crcOf(entry.data);
		const quint32 size = static_cast<quint32>(entry.data.size());

		QByteArray header;
		QDataStream stream(&header, QIODevice::WriteOnly);
		stream.setByteOrder(QDataStream::LittleEndian);
		stream << kLocalHeaderSig << quint16(20) << kUtf8Flag << quint16(0)
			<< time << date << crc << size << size
			<< static_cast<quint16>(name.size()) << quint16(0);
		if (file.write(header) != header.size()
			|| file.write(name) != name.size()
			|| file.write(entry.data) != entry.data.size()) {
			setError(error, QStringLiteral("Ошибка записи архива: %1").arg(file.errorString()));
			return false;
		}

		CentralRecord record;
		record.name = entry.name;
		record.crc = crc;
		record.size = size;
		record.offset = static_cast<quint32>(position);
		central.append(record);
		position += header.size() + name.size() + entry.data.size();
	}

	const qsizetype centralStart = position;
	for (const auto& record : central) {
		const QByteArray name = record.name.toUtf8();
		QByteArray header;
		QDataStream stream(&header, QIODevice::WriteOnly);
		stream.setByteOrder(QDataStream::LittleEndian);
		stream << kCentralHeaderSig << quint16(20) << quint16(20) << kUtf8Flag
			<< quint16(0) << time << date << record.crc << record.size
			<< record.size << static_cast<quint16>(name.size()) << quint16(0)
			<< quint16(0) << quint16(0) << quint16(0) << quint32(0)
			<< record.offset;
		if (file.write(header) != header.size() || file.write(name) != name.size()) {
			setError(error, QStringLiteral("Ошибка записи каталога архива."));
			return false;
		}
		position += header.size() + name.size();
	}
	const qsizetype centralSize = position - centralStart;

	QByteArray end;
	QDataStream stream(&end, QIODevice::WriteOnly);
	stream.setByteOrder(QDataStream::LittleEndian);
	stream << kEndRecordSig << quint16(0) << quint16(0)
		<< static_cast<quint16>(central.size())
		<< static_cast<quint16>(central.size())
		<< static_cast<quint32>(centralSize)
		<< static_cast<quint32>(centralStart) << quint16(0);
	if (file.write(end) != end.size()) {
		setError(error, QStringLiteral("Не удалось завершить архив."));
		return false;
	}
	file.close();
	return true;
}

bool ZipArchive::read(const QString& filePath, QVector<Entry>* entries,
	QString* error) {
	QFile file(filePath);
	if (!file.open(QIODevice::ReadOnly)) {
		setError(error, QStringLiteral("Не удалось открыть архив: %1").arg(file.errorString()));
		return false;
	}
	const QByteArray data = file.readAll();
	if (data.size() < 22) {
		setError(error, QStringLiteral("Файл не является архивом ZIP."));
		return false;
	}

	qsizetype eocd = -1;
	const qsizetype searchFrom = qMax<qsizetype>(0, data.size() - 65557);
	for (qsizetype i = data.size() - 22; i >= searchFrom; i--) {
		if (readLe32(data, i) == kEndRecordSig) {
			eocd = i;
			break;
		}
	}
	if (eocd < 0) {
		setError(error, QStringLiteral("Каталог архива ZIP не найден."));
		return false;
	}

	const int count = readLe16(data, eocd + 10);
	qsizetype offset = readLe32(data, eocd + 16);
	if (count > kMaxEntries || offset < 0 || offset >= data.size()) {
		setError(error, QStringLiteral("Некорректный каталог архива."));
		return false;
	}

	QVector<Entry> result;
	qint64 totalBytes = 0;
	for (int index = 0; index < count; index++) {
		if (offset + 46 > data.size()
			|| readLe32(data, offset) != kCentralHeaderSig) {
			setError(error, QStringLiteral("Повреждена запись каталога архива."));
			return false;
		}
		const quint16 flags = readLe16(data, offset + 8);
		const quint16 method = readLe16(data, offset + 10);
		const quint32 crc = readLe32(data, offset + 16);
		const quint32 compSize = readLe32(data, offset + 20);
		const quint32 uncompSize = readLe32(data, offset + 24);
		const quint16 nameLen = readLe16(data, offset + 28);
		const quint16 extraLen = readLe16(data, offset + 30);
		const quint16 commentLen = readLe16(data, offset + 32);
		const quint32 localOffset = readLe32(data, offset + 42);
		if ((flags & 0x0001) != 0) {
			setError(error, QStringLiteral("Зашифрованные архивы не поддерживаются."));
			return false;
		}
		if (offset + 46 + nameLen + extraLen + commentLen > data.size()) {
			setError(error, QStringLiteral("Обрезанная запись каталога архива."));
			return false;
		}
		const QString name = QString::fromUtf8(data.mid(offset + 46, nameLen));
		offset += 46 + nameLen + extraLen + commentLen;
		if (name.endsWith(QLatin1Char('/'))) {
			continue;
		}

		if (localOffset + 30 > data.size()
			|| readLe32(data, localOffset) != kLocalHeaderSig) {
			setError(error, QStringLiteral("Повреждён заголовок файла в архиве."));
			return false;
		}
		const quint16 localNameLen = readLe16(data, localOffset + 26);
		const quint16 localExtraLen = readLe16(data, localOffset + 28);
		const qsizetype dataStart = localOffset + 30 + localNameLen + localExtraLen;
		if (uncompSize > kMaxEntryBytes
			|| dataStart + compSize > data.size()) {
			setError(error, QStringLiteral("Недопустимый размер файла в архиве."));
			return false;
		}
		const QByteArray compressed = data.mid(dataStart, compSize);
		QByteArray content;
		if (method == 0) {
			content = compressed;
		}
		else if (method == 8) {
			if (!inflateRaw(compressed, uncompSize, &content, error)) {
				return false;
			}
		}
		else {
			setError(error, QStringLiteral("Метод сжатия архива не поддерживается."));
			return false;
		}
		if (content.size() != uncompSize || crcOf(content) != crc) {
			setError(error, QStringLiteral("Контрольная сумма файла в архиве не совпала."));
			return false;
		}
		totalBytes += content.size();
		if (totalBytes > kMaxTotalBytes) {
			setError(error, QStringLiteral("Архив слишком большой после распаковки."));
			return false;
		}
		result.append({ name, content });
	}

	if (entries) {
		*entries = result;
	}
	return true;
}
