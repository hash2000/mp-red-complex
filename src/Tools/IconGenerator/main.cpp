// Генератор растровых ресурсов значка RedComplex: SVG -> PNG -> ICO.
// Использует Qt Svg, уже входящий в зависимости проекта, поэтому не требует
// Inkscape, ImageMagick или других внешних инструментов.
#include <QBuffer>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QStringList>
#include <QVector>

#include <cstdint>
#include <utility>

namespace {

/// Размеры, которые нужны Windows и Qt: от 16 до 512 px. ICO берёт до 256 px.
const QVector<int> kDefaultSizes{16, 20, 24, 32, 40, 48, 64, 128, 256, 512, 1024};

struct IcoEntry {
	int size = 0;
	QByteArray png;
};

void appendLe16(QByteArray& data, quint16 value) {
	data.append(static_cast<char>(value & 0xFF));
	data.append(static_cast<char>((value >> 8) & 0xFF));
}

void appendLe32(QByteArray& data, quint32 value) {
	data.append(static_cast<char>(value & 0xFF));
	data.append(static_cast<char>((value >> 8) & 0xFF));
	data.append(static_cast<char>((value >> 16) & 0xFF));
	data.append(static_cast<char>((value >> 24) & 0xFF));
}

QByteArray encodePng(const QImage& image) {
	QByteArray data;
	QBuffer buffer(&data);
	buffer.open(QIODevice::WriteOnly);
	if (!image.save(&buffer, "PNG")) {
		return {};
	}
	return data;
}

/// ICO с PNG-кадрами: формат Vista+ поддерживает PNG для любого размера,
/// поэтому отдельные DIB-кадры не нужны.
bool writeIco(const QVector<IcoEntry>& entries, const QString& path) {
	if (entries.isEmpty()) {
		return false;
	}

	const quint16 count = static_cast<quint16>(entries.size());
	QByteArray data;
	// ICONDIR: reserved, type = 1 (icon), count.
	appendLe16(data, 0);
	appendLe16(data, 1);
	appendLe16(data, count);

	quint32 offset = 6 + 16 * count;
	for (const auto& entry : entries) {
		const auto dimension = static_cast<quint8>(entry.size >= 256 ? 0 : entry.size);
		data.append(static_cast<char>(dimension)); // width, 0 = 256
		data.append(static_cast<char>(dimension)); // height
		data.append('\0');                         // palette size
		data.append('\0');                         // reserved
		appendLe16(data, 1);                       // color planes
		appendLe16(data, 32);                      // bits per pixel
		appendLe32(data, static_cast<quint32>(entry.png.size()));
		appendLe32(data, offset);
		offset += static_cast<quint32>(entry.png.size());
	}

	for (const auto& entry : entries) {
		data.append(entry.png);
	}

	QFile file(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}
	return file.write(data) == data.size();
}

QVector<int> parseSizes(const QString& text, bool* ok) {
	QVector<int> sizes;
	for (const auto& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		bool valid = false;
		const int size = part.trimmed().toInt(&valid);
		if (!valid || size < 8 || size > 1024) {
			*ok = false;
			return {};
		}
		sizes.append(size);
	}
	*ok = !sizes.isEmpty();
	return sizes;
}

} // namespace

int main(int argc, char** argv) {
	QCoreApplication application(argc, argv);
	QCoreApplication::setApplicationName(QStringLiteral("IconGenerator"));

	QCommandLineParser parser;
	parser.setApplicationDescription(
		QStringLiteral("Renders an SVG icon into PNG sizes and a Windows ICO."));
	parser.addHelpOption();
	parser.addOption(QCommandLineOption(
		QStringList{QStringLiteral("s"), QStringLiteral("svg")},
		QStringLiteral("SVG source file."), QStringLiteral("path")));
	parser.addOption(QCommandLineOption(
		QStringList{QStringLiteral("o"), QStringLiteral("out")},
		QStringLiteral("Output directory."), QStringLiteral("path")));
	parser.addOption(QCommandLineOption(
		QStringList{QStringLiteral("sizes")},
		QStringLiteral("Comma-separated PNG sizes."),
		QStringLiteral("list"),
		QStringLiteral("16,20,24,32,40,48,64,128,256,512,1024")));
	parser.process(application);

	const QString svgPath = parser.value(QStringLiteral("svg"));
	const QString outputPath = parser.value(QStringLiteral("out"));
	if (svgPath.isEmpty() || outputPath.isEmpty()) {
		parser.showHelp(1);
		return 1;
	}

	bool sizesValid = false;
	const auto sizes = parseSizes(parser.value(QStringLiteral("sizes")), &sizesValid);
	if (!sizesValid) {
		qCritical("Invalid --sizes list.");
		return 1;
	}

	QSvgRenderer renderer;
	if (!renderer.load(svgPath)) {
		qCritical("Cannot load SVG: %s", qPrintable(svgPath));
		return 1;
	}

	const QFileInfo source(svgPath);
	const QString baseName = source.completeBaseName();
	QDir outputDirectory(outputPath);
	if (!outputDirectory.exists() && !outputDirectory.mkpath(QStringLiteral("."))) {
		qCritical("Cannot create output directory: %s", qPrintable(outputPath));
		return 1;
	}

	QVector<IcoEntry> icoEntries;
	for (int size : std::as_const(sizes)) {
		QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);

		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
		renderer.render(&painter, QRectF(0, 0, size, size));
		painter.end();

		const QString pngPath = outputDirectory.filePath(
			QStringLiteral("%1-%2.png").arg(baseName).arg(size));
		if (!image.save(pngPath, "PNG")) {
			qCritical("Cannot write PNG: %s", qPrintable(pngPath));
			return 1;
		}
		qInfo("PNG %dx%d -> %s", size, size, qPrintable(pngPath));

		if (size <= 256) {
			icoEntries.append(IcoEntry{size, encodePng(image)});
		}
	}

	const QString icoPath = outputDirectory.filePath(baseName + QStringLiteral(".ico"));
	if (!writeIco(icoEntries, icoPath)) {
		qCritical("Cannot write ICO: %s", qPrintable(icoPath));
		return 1;
	}
	qInfo("ICO (%d sizes) -> %s", static_cast<int>(icoEntries.size()), qPrintable(icoPath));
	return 0;
}
