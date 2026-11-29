#pragma once
#include "Content/DirectoryExplorerModule/models/directory_entry.h"

#include <QByteArray>
#include <QString>

#include <optional>

/// Источник директорий: локальный или сетевой диск, zip-архив, web-сервер.
///
/// Источник отвечает только за свою схему адресов и не знает о панелях и
/// документах. Все операции синхронные: оболочка ожидает источник в GUI-потоке,
/// поэтому реализации должны быть быстрыми; для сетевых источников это
/// осознанное ограничение текущей версии.
class IDirectorySource {
public:
	virtual ~IDirectorySource() = default;

	/// Основная схема источника (`file`, `lan`, `zip`, `http`, ...).
	virtual QString scheme() const = 0;

	/// Умеет ли источник обслуживать этот адрес (у file-источника — и lan).
	virtual bool canHandle(const DirectoryAddress& address) const = 0;

	/// Содержимое каталога. `error` заполняется при ошибке; пустой список
	/// при пустой ошибке означает пустой каталог.
	virtual DirectoryEntryList list(const DirectoryAddress& directory, QString& error) const = 0;

	/// Описание одного элемента (каталог или файл).
	virtual std::optional<DirectoryEntry> stat(const DirectoryAddress& address,
		QString& error) const = 0;

	/// Прочитать файл целиком. Нужен для копирования между источниками
	/// и для просмотра/редактирования.
	virtual QByteArray readFile(const DirectoryAddress& file, QString& error) const = 0;

	/// Записать файл целиком (создать или перезаписать).
	virtual bool writeFile(const DirectoryAddress& file, const QByteArray& data,
		QString& error) = 0;

	virtual bool createDirectory(const DirectoryAddress& directory, QString& error) = 0;

	/// Удалить файл или каталог со всем содержимым.
	virtual bool remove(const DirectoryAddress& address, QString& error) = 0;

	/// Переименовать элемент; новое имя не должно содержать разделителей.
	virtual bool rename(const DirectoryAddress& address, const QString& newName,
		QString& error) = 0;

	virtual bool isWritable(const DirectoryAddress& directory) const = 0;

	/// Быстрое копирование средствами источника (например, QFile::copy).
	/// false без заполнения `error` означает «не поддерживается» — сервис
	/// выполнит универсальное копирование через list/readFile/writeFile.
	virtual bool copyRecursive(const DirectoryAddress& from, const DirectoryAddress& to,
		QString& error) {
		Q_UNUSED(from);
		Q_UNUSED(to);
		Q_UNUSED(error);
		return false;
	}
};
