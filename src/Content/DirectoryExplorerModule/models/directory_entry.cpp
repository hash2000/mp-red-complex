#include "Content/DirectoryExplorerModule/models/directory_entry.h"

#include <QLocale>

QString directorySizeText(const DirectoryEntry& entry) {
	if (entry.isDirectory) {
		return QStringLiteral("<DIR>");
	}

	if (entry.size < 1024) {
		return QStringLiteral("%1 B").arg(entry.size);
	}

	static const char* const units[] = { "КБ", "МБ", "ГБ", "ТБ", "ПБ" };
	double value = static_cast<double>(entry.size);
	int unit = 0;
	while (value >= 1024.0 && unit < 4) {
		value /= 1024.0;
		unit++;
	}

	const int precision = value < 10.0 ? 1 : 0;
	return QStringLiteral("%1 %2")
		.arg(QLocale().toString(value, 'f', precision),
			QString::fromUtf8(units[unit]));
}

QString directoryAttributesText(const DirectoryEntry& entry) {
	return entry.attributes.join(QLatin1Char(' '));
}

QStringList directoryColumnTitles() {
	return {
		QStringLiteral("Имя"),
		QStringLiteral("Размер"),
		QStringLiteral("Изменён"),
		QStringLiteral("Тип"),
		QStringLiteral("Атрибуты"),
	};
}
