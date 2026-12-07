#include "Libs/DataStream/paged_text/paged_spill_store.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QTemporaryFile>
#include <QtGlobal>

namespace {
/// Версия формата записи страницы в файле подкачки.
constexpr qint32 kSpillRecordVersion = 1;
/// Минимальный размер одной строки в записи (счётчик длины QString).
constexpr qint64 kMinLineBytes = 4;
} // namespace

class PagedSpillStore::Private {
public:
	Private() {
		const QString pattern = QDir(QDir::tempPath()).filePath(
			QStringLiteral("redcomplex-paged-XXXXXX"));
		file.setFileTemplate(pattern);
		file.setAutoRemove(true);
		valid = file.open();
	}

	QString path() const {
		return valid ? file.fileName() : QString();
	}

	QTemporaryFile file;
	bool valid = false;
};

PagedSpillStore::PagedSpillStore()
	: d(std::make_unique<Private>()) {
}

PagedSpillStore::~PagedSpillStore() = default;

bool PagedSpillStore::isValid() const {
	return d->valid;
}

QString PagedSpillStore::description() const {
	return d->path();
}

bool PagedSpillStore::write(const QStringList& lines, qint64& token) {
	if (!d->valid || !d->file.isOpen() || !d->file.seek(d->file.size())) {
		return false;
	}

	// Запись собирается целиком: недописанный хвост не должен стать
	// «валидной» записью, если файл закончится на середине строки.
	QByteArray record;
	{
		QDataStream out(&record, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_6_0);
		out << kSpillRecordVersion;
		out << static_cast<quint32>(lines.size());
		for (const QString& line : lines) {
			out << line;
		}
		if (out.status() != QDataStream::Ok) {
			return false;
		}
	}

	const qint64 start = d->file.pos();
	if (d->file.write(record) != record.size()) {
		return false;
	}
	// Данные должны быть видны читателю, который откроет файл отдельно.
	d->file.flush();

	token = start;
	return true;
}

bool PagedSpillStore::read(qint64 token, QStringList& lines) const {
	lines.clear();
	if (!d->valid || token < 0) {
		return false;
	}

	QFile reader(d->path());
	if (!reader.open(QIODevice::ReadOnly)) {
		return false;
	}
	if (!reader.seek(token)) {
		return false;
	}

	const qint64 remaining = reader.size() - token;
	QDataStream in(&reader);
	in.setVersion(QDataStream::Qt_6_0);
	qint32 version = 0;
	quint32 count = 0;
	in >> version >> count;
	// Каждая строка в записи занимает минимум 4 байта длины: счётчик,
	// который не может уложиться в остаток файла, — признак порчи.
	if (in.status() != QDataStream::Ok || version != kSpillRecordVersion
		|| static_cast<qint64>(count) * kMinLineBytes > remaining) {
		return false;
	}

	QStringList result;
	result.reserve(static_cast<int>(count));
	for (quint32 i = 0; i < count; i++) {
		QString line;
		in >> line;
		if (in.status() != QDataStream::Ok) {
			return false;
		}
		result.append(line);
	}

	lines = result;
	return true;
}

void PagedSpillStore::clear() {
	if (!d->valid || !d->file.isOpen()) {
		return;
	}

	d->file.resize(0);
	d->file.seek(0);
}
