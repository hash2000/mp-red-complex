#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

/// Минимальный писатель ZIP-архивов: deflate через ZLIB, UTF-8 имена,
/// методы store и deflate. Достаточен для диагностического архива, который
/// пользователь отправляет вручную.
class DiagnosticsZipWriter {
public:
	DiagnosticsZipWriter() = default;
	DiagnosticsZipWriter(const DiagnosticsZipWriter&) = delete;
	DiagnosticsZipWriter& operator=(const DiagnosticsZipWriter&) = delete;

	/// Добавляет файл. Имя внутри архива приводится к прямым слэшам;
	/// дубликаты и выход за пределы каталога отклоняются.
	bool addFile(const QString& archivePath, const QByteArray& data,
		QString* error = nullptr);
	bool addTextFile(const QString& archivePath, const QString& text);

	int entryCount() const;
	QStringList entryNames() const;

	QByteArray toByteArray(QString* error = nullptr) const;
	bool writeTo(const QString& filePath, QString* error = nullptr) const;

private:
	struct Entry {
		QString name;
		quint32 crc = 0;
		quint32 compressedSize = 0;
		quint32 uncompressedSize = 0;
		quint16 method = 0;
		quint32 localHeaderOffset = 0;
	};

	static QByteArray deflateRaw(const QByteArray& data);
	static quint32 crc32Of(const QByteArray& data);
	static QString normalizeName(const QString& archivePath);

	QByteArray payload;
	QVector<Entry> entries;
};
