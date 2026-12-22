#include "test_diag.h"
#include "Libs/Diag/bundle/diagnostics_bundle.h"
#include "Libs/Diag/bundle/diagnostics_zip_writer.h"
#include "Libs/Diag/log/log_service.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QTemporaryDir>

#include <zlib.h>

namespace {

constexpr quint32 kEndOfCentralDirectorySignature = 0x06054b50;
constexpr quint32 kCentralHeaderSignature = 0x02014b50;
constexpr quint32 kLocalHeaderSignature = 0x04034b50;
constexpr quint16 kMethodDeflate = 8;

quint16 readU16(const QByteArray& data, int offset) {
	return static_cast<quint16>(static_cast<uchar>(data.at(offset)))
		| static_cast<quint16>(static_cast<uchar>(data.at(offset + 1)) << 8);
}

quint32 readU32(const QByteArray& data, int offset) {
	return static_cast<quint32>(readU16(data, offset))
		| (static_cast<quint32>(readU16(data, offset + 2)) << 16);
}

quint32 crc32Of(const QByteArray& data) {
	auto crc = crc32(0L, Z_NULL, 0);
	crc = crc32(crc, reinterpret_cast<const Bytef*>(data.constData()),
		static_cast<uInt>(data.size()));
	return static_cast<quint32>(crc);
}

QByteArray inflateRaw(const QByteArray& data) {
	z_stream stream{};
	if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
		return {};
	}

	stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
	stream.avail_in = static_cast<uInt>(data.size());

	QByteArray output;
	QByteArray chunk(16384, Qt::Uninitialized);

	int result = Z_OK;
	while (result != Z_STREAM_END) {
		stream.next_out = reinterpret_cast<Bytef*>(chunk.data());
		stream.avail_out = static_cast<uInt>(chunk.size());

		result = inflate(&stream, Z_NO_FLUSH);
		if (result != Z_OK && result != Z_STREAM_END) {
			inflateEnd(&stream);
			return {};
		}

		const auto produced = static_cast<int>(chunk.size() - static_cast<int>(stream.avail_out));
		output.append(chunk.constData(), produced);

		if (result == Z_OK && produced == 0 && stream.avail_in == 0) {
			break;
		}
	}

	inflateEnd(&stream);
	return output;
}

/// Чтение архива для проверки: разбирает центральный каталог и распаковывает
/// записи. Проверяет, что архив читается независимым кодом, а не только
/// писателем.
QMap<QString, QByteArray> readArchive(const QString& path, bool* ok) {
	if (ok) {
		*ok = false;
	}

	QMap<QString, QByteArray> result;

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return result;
	}

	const auto data = file.readAll();
	if (data.size() < 22) {
		return result;
	}

	int endOfCentralDirectory = -1;
	for (int index = data.size() - 22; index >= 0; index--) {
		if (readU32(data, index) == kEndOfCentralDirectorySignature) {
			endOfCentralDirectory = index;
			break;
		}
	}
	if (endOfCentralDirectory < 0) {
		return result;
	}

	const auto count = readU16(data, endOfCentralDirectory + 10);
	auto offset = static_cast<int>(readU32(data, endOfCentralDirectory + 16));

	for (int index = 0; index < count; index++) {
		if (offset + 46 > data.size() || readU32(data, offset) != kCentralHeaderSignature) {
			return {};
		}

		const auto method = readU16(data, offset + 10);
		const auto crc = readU32(data, offset + 16);
		const auto compressedSize = static_cast<int>(readU32(data, offset + 20));
		const auto nameLength = readU16(data, offset + 28);
		const auto extraLength = readU16(data, offset + 30);
		const auto commentLength = readU16(data, offset + 32);
		const auto localHeaderOffset = static_cast<int>(readU32(data, offset + 42));

		if (offset + 46 + nameLength > data.size()) {
			return {};
		}

		const auto name = QString::fromUtf8(data.mid(offset + 46, nameLength));

		if (readU32(data, localHeaderOffset) != kLocalHeaderSignature) {
			return {};
		}

		const auto localNameLength = readU16(data, localHeaderOffset + 26);
		const auto localExtraLength = readU16(data, localHeaderOffset + 28);
		const auto dataOffset = localHeaderOffset + 30 + localNameLength + localExtraLength;

		if (dataOffset + compressedSize > data.size()) {
			return {};
		}

		const auto raw = data.mid(dataOffset, compressedSize);
		const auto content = method == kMethodDeflate ? inflateRaw(raw) : raw;

		// Контрольная сумма — то, что проверит Проводник Windows при открытии.
		if (crc32Of(content) != crc) {
			return {};
		}

		result.insert(name, content);

		offset += 46 + nameLength + extraLength + commentLength;
	}

	if (ok) {
		*ok = true;
	}
	return result;
}

} // namespace

void TestDiag::testZip_WritesReadableArchive() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto path = directory.filePath(QStringLiteral("test.zip"));
	const auto text = QStringLiteral("manifest text ").repeated(100);

	DiagnosticsZipWriter writer;
	QVERIFY(writer.addTextFile(QStringLiteral("manifest.json"), text));
	QVERIFY(writer.addFile(QStringLiteral("logs/empty.log"), QByteArray()));

	QString error;
	QVERIFY2(writer.writeTo(path, &error), qPrintable(error));

	bool ok = false;
	const auto entries = readArchive(path, &ok);
	QVERIFY(ok);
	QCOMPARE(entries.size(), 2);
	QCOMPARE(entries.value(QStringLiteral("manifest.json")), text.toUtf8());
	QVERIFY(entries.contains(QStringLiteral("logs/empty.log")));
	QVERIFY(entries.value(QStringLiteral("logs/empty.log")).isEmpty());
}

void TestDiag::testBundle_ContainsManifestLogsAndBreadcrumbs() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogService service;
	LogServiceOptions options;
	options.minimumLevel = LogLevel::Debug;
	QVERIFY2(service.start(options), qPrintable(service.lastError()));

	LogFileOptions fileOptions;
	fileOptions.directory = directory.filePath(QStringLiteral("logs"));
	fileOptions.baseName = QStringLiteral("bundle");
	QVERIFY2(service.enableFileLogging(fileOptions), qPrintable(service.lastError()));

	service.addBreadcrumb(QStringLiteral("ui"), QStringLiteral("document opened"));
	qWarning().noquote() << QLatin1String("bundle marker");

	DiagnosticsBundleRequest request;
	request.archivePath = directory.filePath(QStringLiteral("diag.zip"));
	request.extraManifest.insert(QStringLiteral("profile"), QStringLiteral("default"));

	QString error;
	QVERIFY2(DiagnosticsBundle::write(request, service, &error), qPrintable(error));

	bool ok = false;
	const auto entries = readArchive(request.archivePath, &ok);
	QVERIFY(ok);
	QVERIFY(entries.contains(QStringLiteral("manifest.json")));
	QVERIFY(entries.contains(QStringLiteral("logs/records.jsonl")));
	QVERIFY(entries.contains(QStringLiteral("breadcrumbs.json")));

	const auto manifest = QJsonDocument::fromJson(
		entries.value(QStringLiteral("manifest.json"))).object();
	QCOMPARE(manifest.value(QStringLiteral("bundle.version")).toInt(), 1);
	QVERIFY(manifest.contains(QStringLiteral("qt.runtime")));
	QCOMPARE(manifest.value(QStringLiteral("extra")).toObject()
		.value(QStringLiteral("profile")).toString(), QStringLiteral("default"));

	const auto records = QString::fromUtf8(
		entries.value(QStringLiteral("logs/records.jsonl")));
	QVERIFY(records.contains(QStringLiteral("bundle marker")));

	const auto breadcrumbs = QJsonDocument::fromJson(
		entries.value(QStringLiteral("breadcrumbs.json"))).array();
	QCOMPARE(breadcrumbs.size(), 1);

	service.stop();
}
