#pragma once
#include <QDateTime>
#include <QString>
#include <QtGlobal>

/// База данных, зарегистрированная в реестре `DatabasesService`.
///
/// Описание собирается из реестра, типа базы и файловой системы: путь,
/// шифрование и настройки WAL приходят из типа, признаки файла — из каталога
/// профиля.
struct DatabaseStoreInfo {
	QString alias;
	QString type;
	QString path;
	bool encrypted = false;
	int walCheckInterval = 0;
	int walMaxSizeMb = 0;
	bool fileExists = false;
	qint64 fileSize = 0;
	int backupCount = 0;
	QDateTime lastBackupAt;
};

/// Файл резервной копии базы данных.
struct DatabaseBackupInfo {
	QString alias;
	QString path;
	QDateTime createdAt;
	qint64 size = 0;
	/// Копия, созданная автоматически перед восстановлением.
	bool automatic = false;
};
