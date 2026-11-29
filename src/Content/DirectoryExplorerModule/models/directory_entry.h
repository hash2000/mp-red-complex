#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"

#include <QDateTime>
#include <QFile>
#include <QList>
#include <QString>
#include <QStringList>

/// Запись каталога: файл или подкаталог.
struct DirectoryEntry {
	QString name;
	DirectoryAddress address;
	bool isDirectory = false;
	qint64 size = 0;
	QDateTime modified;
	QString type;
	QStringList attributes;
	bool isHidden = false;
	bool isReadOnly = false;
	bool isExecutable = false;
	bool isSymLink = false;
};

using DirectoryEntryList = QList<DirectoryEntry>;

/// Размер в человекочитаемом виде: «<DIR>» для каталога, «12,3 КБ» для файла.
QString directorySizeText(const DirectoryEntry& entry);

/// Атрибуты одной строкой (например, «R H»).
QString directoryAttributesText(const DirectoryEntry& entry);

/// Заголовки колонок панели: имя, размер, изменён, тип, атрибуты.
QStringList directoryColumnTitles();
