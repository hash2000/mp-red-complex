#pragma once
#include "Content/DirectoryExplorerModule/models/directory_entry.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <vector>

class IDirectorySource;

/// Фасад доступа к директориям разных источников.
///
/// Сервис хранит зарегистрированные источники (локальная ФС и сеть, zip,
/// http/https), разбирает адреса во внутреннем стандарте DirectoryAddress
/// и выполняет операции над элементами. Панели и команды работают только
/// через сервис и не знают, какой источник обслуживает адрес.
class DirectoryExplorerService {
public:
	DirectoryExplorerService();
	~DirectoryExplorerService();

	DirectoryExplorerService(const DirectoryExplorerService&) = delete;
	DirectoryExplorerService& operator=(const DirectoryExplorerService&) = delete;

	/// Разобрать адрес; относительный путь разрешается относительно `base`.
	/// `error` заполняется, если адрес некорректен.
	std::optional<DirectoryAddress> resolve(const QString& text,
		const DirectoryAddress& base = DirectoryAddress(), QString* error = nullptr) const;

	DirectoryAddress home() const;
	DirectoryAddress root() const;

	DirectoryEntryList list(const DirectoryAddress& directory, QString& error) const;
	std::optional<DirectoryEntry> stat(const DirectoryAddress& address, QString& error) const;
	bool exists(const DirectoryAddress& address) const;

	QByteArray readFile(const DirectoryAddress& file, QString& error) const;
	bool writeFile(const DirectoryAddress& file, const QByteArray& data, QString& error);
	bool createDirectory(const DirectoryAddress& directory, QString& error);
	bool remove(const DirectoryAddress& address, QString& error);
	bool rename(const DirectoryAddress& address, const QString& newName, QString& error);
	bool isWritable(const DirectoryAddress& directory) const;

	/// Скопировать элемент в каталог `targetDirectory`. Копия получает имя
	/// исходного элемента. `overwrite` разрешает замену существующей копии.
	bool copy(const DirectoryAddress& source, const DirectoryAddress& targetDirectory,
		bool overwrite, QString& error);

	/// Переместить элемент: копирование и удаление исходника.
	bool move(const DirectoryAddress& source, const DirectoryAddress& targetDirectory,
		bool overwrite, QString& error);

	/// Зарегистрированные схемы (для подсказок и документации).
	QStringList schemes() const;

	/// Ошибка последней операции (пустая строка — ошибки не было).
	QString lastError() const;

private:
	IDirectorySource* sourceFor(const DirectoryAddress& address) const;
	void registerSource(std::unique_ptr<IDirectorySource> source);

	bool copyEntry(IDirectorySource& source, const DirectoryAddress& from,
		IDirectorySource& target, const DirectoryAddress& to, QString& error);
	void fail(const QString& message, QString& error) const;

	std::vector<std::unique_ptr<IDirectorySource>> _sources;
	mutable QString _lastError;
};
