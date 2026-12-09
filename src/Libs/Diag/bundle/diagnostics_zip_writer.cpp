#include "Libs/Diag/bundle/diagnostics_zip_writer.h"

#include <QDateTime>
#include <QSaveFile>

#include <limits>

#include <zlib.h>

namespace {

constexpr quint32 kLocalHeaderSignature = 0x04034b50;
constexpr quint32 kCentralHeaderSignature = 0x02014b50;
constexpr quint32 kEndOfCentralDirectorySignature = 0x06054b50;
constexpr quint16 kVersion = 20;
constexpr quint16 kUtf8Flag = 0x0800;
constexpr quint16 kMethodStore = 0;
constexpr quint16 kMethodDeflate = 8;

/// Ниже этого размера сжатие не даёт выигрыша, а накладные расходы заметны.
constexpr int kMinCompressSize = 256;

void appendU16(QByteArray& target, quint16 value) {
	target.append(static_cast<char>(value & 0xFF));
	target.append(static_cast<char>((value >> 8) & 0xFF));
}

void appendU32(QByteArray& target, quint32 value) {
	appendU16(target, static_cast<quint16>(value & 0xFFFF));
	appendU16(target, static_cast<quint16>((value >> 16) & 0xFFFF));
}

void appendDosDateTime(QByteArray& target) {
	const auto local = QDateTime::currentDateTime();
	const auto date = local.date();
	const auto time = local.time();

	const auto year = static_cast<quint16>(qBound(1980, date.year(), 2107) - 1980);
	const auto dosDate = static_cast<quint16>((year << 9)
		| (date.month() << 5)
		| date.day());
	const auto dosTime = static_cast<quint16>((time.hour() << 11)
		| (time.minute() << 5)
		| (time.second() / 2));

	appendU16(target, dosTime);
	appendU16(target, dosDate);
}

} // namespace

bool DiagnosticsZipWriter::addFile(const QString& archivePath,
	const QByteArray& data, QString* error) {
	const auto name = normalizeName(archivePath);
	if (name.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Недопустимое имя файла в архиве: %1")
				.arg(archivePath);
		}
		return false;
	}

	for (const auto& existing : entries) {
		if (existing.name == name) {
			if (error) {
				*error = QStringLiteral("Файл уже добавлен в архив: %1").arg(name);
			}
			return false;
		}
	}

	if (static_cast<quint64>(data.size()) > 0xFFFFFFFFu
		|| static_cast<quint64>(payload.size()) > 0xFFFFFFFFu) {
		if (error) {
			*error = QStringLiteral("Архив слишком велик для ZIP без ZIP64.");
		}
		return false;
	}

	Entry entry;
	entry.name = name;
	entry.crc = crc32Of(data);
	entry.uncompressedSize = static_cast<quint32>(data.size());
	entry.localHeaderOffset = static_cast<quint32>(payload.size());

	QByteArray compressed;
	if (data.size() >= kMinCompressSize) {
		compressed = deflateRaw(data);
	}

	const bool useDeflate = !compressed.isEmpty()
		&& compressed.size() < data.size();

	entry.method = useDeflate ? kMethodDeflate : kMethodStore;
	entry.compressedSize = useDeflate
		? static_cast<quint32>(compressed.size())
		: entry.uncompressedSize;

	const auto nameBytes = name.toUtf8();
	if (nameBytes.size() > 0xFFFF) {
		if (error) {
			*error = QStringLiteral("Слишком длинное имя файла в архиве: %1").arg(name);
		}
		return false;
	}

	appendU32(payload, kLocalHeaderSignature);
	appendU16(payload, kVersion);
	appendU16(payload, kUtf8Flag);
	appendU16(payload, entry.method);
	appendDosDateTime(payload);
	appendU32(payload, entry.crc);
	appendU32(payload, entry.compressedSize);
	appendU32(payload, entry.uncompressedSize);
	appendU16(payload, static_cast<quint16>(nameBytes.size()));
	appendU16(payload, 0);
	payload.append(nameBytes);
	payload.append(useDeflate ? compressed : data);

	entries.append(entry);
	return true;
}

bool DiagnosticsZipWriter::addTextFile(const QString& archivePath,
	const QString& text) {
	return addFile(archivePath, text.toUtf8());
}

int DiagnosticsZipWriter::entryCount() const {
	return entries.size();
}

QStringList DiagnosticsZipWriter::entryNames() const {
	QStringList names;
	names.reserve(entries.size());
	for (const auto& entry : entries) {
		names.append(entry.name);
	}
	return names;
}

QByteArray DiagnosticsZipWriter::toByteArray(QString* error) const {
	if (entries.size() > 0xFFFF) {
		if (error) {
			*error = QStringLiteral("Слишком много файлов для ZIP без ZIP64.");
		}
		return {};
	}

	QByteArray central;
	for (const auto& entry : entries) {
		const auto nameBytes = entry.name.toUtf8();

		appendU32(central, kCentralHeaderSignature);
		appendU16(central, kVersion);		// версия создателя
		appendU16(central, kVersion);		// минимальная версия для чтения
		appendU16(central, kUtf8Flag);
		appendU16(central, entry.method);
		appendDosDateTime(central);
		appendU32(central, entry.crc);
		appendU32(central, entry.compressedSize);
		appendU32(central, entry.uncompressedSize);
		appendU16(central, static_cast<quint16>(nameBytes.size()));
		appendU16(central, 0);			// extra
		appendU16(central, 0);			// comment
		appendU16(central, 0);			// номер диска
		appendU16(central, 0);			// внутренние атрибуты
		appendU32(central, 0);			// внешние атрибуты
		appendU32(central, entry.localHeaderOffset);
		central.append(nameBytes);
	}

	if (static_cast<quint64>(payload.size()) > 0xFFFFFFFFu
		|| static_cast<quint64>(central.size()) > 0xFFFFFFFFu) {
		if (error) {
			*error = QStringLiteral("Архив слишком велик для ZIP без ZIP64.");
		}
		return {};
	}

	QByteArray result = payload;
	const auto centralOffset = static_cast<quint32>(result.size());
	result.append(central);

	appendU32(result, kEndOfCentralDirectorySignature);
	appendU16(result, 0);
	appendU16(result, 0);
	appendU16(result, static_cast<quint16>(entries.size()));
	appendU16(result, static_cast<quint16>(entries.size()));
	appendU32(result, static_cast<quint32>(central.size()));
	appendU32(result, centralOffset);
	appendU16(result, 0);

	return result;
}

bool DiagnosticsZipWriter::writeTo(const QString& filePath, QString* error) const {
	const auto bytes = toByteArray(error);
	if (bytes.isEmpty()) {
		return false;
	}

	QSaveFile file(filePath);
	if (!file.open(QIODevice::WriteOnly)) {
		if (error) {
			*error = QStringLiteral("Не удалось открыть архив %1: %2")
				.arg(filePath, file.errorString());
		}
		return false;
	}

	if (file.write(bytes) != bytes.size()) {
		if (error) {
			*error = QStringLiteral("Не удалось записать архив %1: %2")
				.arg(filePath, file.errorString());
		}
		return false;
	}

	return file.commit();
}

QString DiagnosticsZipWriter::normalizeName(const QString& archivePath) {
	QString name = archivePath;
	name.replace(QLatin1Char('\\'), QLatin1Char('/'));

	while (name.startsWith(QLatin1Char('/'))) {
		name.remove(0, 1);
	}

	if (name.isEmpty() || name.contains(QStringLiteral(".."))
		|| name.endsWith(QLatin1Char('/'))) {
		return {};
	}

	return name;
}

QByteArray DiagnosticsZipWriter::deflateRaw(const QByteArray& data) {
	z_stream stream{};
	if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
			Z_DEFAULT_STRATEGY) != Z_OK) {
		return {};
	}

	const auto bound = static_cast<int>(deflateBound(&stream,
		static_cast<uLong>(data.size())));
	QByteArray output(static_cast<qsizetype>(bound), Qt::Uninitialized);

	stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
	stream.avail_in = static_cast<uInt>(data.size());
	stream.next_out = reinterpret_cast<Bytef*>(output.data());
	stream.avail_out = static_cast<uInt>(output.size());

	const int result = deflate(&stream, Z_FINISH);
	const auto produced = output.size() - static_cast<int>(stream.avail_out);
	deflateEnd(&stream);

	if (result != Z_STREAM_END) {
		return {};
	}

	output.resize(produced);
	return output;
}

quint32 DiagnosticsZipWriter::crc32Of(const QByteArray& data) {
	auto crc = crc32(0L, Z_NULL, 0);
	crc = crc32(crc, reinterpret_cast<const Bytef*>(data.constData()),
		static_cast<uInt>(data.size()));
	return static_cast<quint32>(crc);
}
