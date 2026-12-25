#pragma once
#include <QByteArray>
#include <QString>
#include <QVector>

/// Минимальный архиватор ZIP без сторонних зависимостей (кроме zlib).
///
/// Пишет записи без сжатия (метод 0: png/jpg/webp уже сжаты), читает методы 0 и 8
/// (deflate) с проверкой CRC32 и пределов размера. Имена записей трактуются как
/// UTF-8; распаковка возвращает данные в память, на диск ничего не записывается.
namespace ZipArchive {

struct Entry {
	QString name;
	QByteArray data;
};

bool write(const QString& filePath, const QVector<Entry>& entries,
	QString* error = nullptr);

bool read(const QString& filePath, QVector<Entry>* entries,
	QString* error = nullptr);

} // namespace ZipArchive
