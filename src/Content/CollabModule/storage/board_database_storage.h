#pragma once
#include "Libs/Board/storage/board_storage.h"

#include <QString>

class DatabasesService;

/// Сохранение доски в отдельный файл базы данных типа `board`.
///
/// Каждая доска — собственная база: путь выбирается пользователем, регистрация
/// в databases.yaml не нужна. Соединение открывается через
/// DatabasesService::connection("board", path), поэтому миграции применяются
/// автоматически, а WAL обслуживается общим менеджером.
class BoardDatabaseStorage final : public IBoardStorage {
public:
	BoardDatabaseStorage(DatabasesService* databases, QString path);

	QString kind() const override;
	QString location() const override;
	bool save(const QByteArray& data, QString* error = nullptr) override;
	std::optional<QByteArray> load(QString* error = nullptr) override;

	/// Проверить, что существующий файл — база доски, а не чужой SQLite.
	/// Нужно до открытия: миграции типа `board` не должны добавлять таблицы в
	/// чужой файл.
	static bool isBoardFile(const QString& path, QString* error = nullptr);

private:
	DatabasesService* _databases = nullptr;
	QString _path;
};
