#pragma once
#include "Content/DirectoryExplorerModule/services/i_directory_source.h"

#include <QHash>
#include <QSet>
#include <QString>
#include <QVariant>

#include <memory>

/// Каталог внутри zip-архива (только чтение).
///
/// Адрес: `zip://C:/archives/data.zip!/docs`. Архив читается напрямую:
/// центральный каталог даёт список элементов, локальные заголовки — данные.
/// Поддерживаются методы stored и deflate, имена в UTF-8 и локальной
/// кодировке; ZIP64 и шифрование пока не поддерживаются.
class ZipDirectorySource final : public IDirectorySource {
public:
	ZipDirectorySource();
	~ZipDirectorySource() override;

	QString scheme() const override;
	bool canHandle(const DirectoryAddress& address) const override;

	DirectoryEntryList list(const DirectoryAddress& directory, QString& error) const override;
	std::optional<DirectoryEntry> stat(const DirectoryAddress& address,
		QString& error) const override;
	QByteArray readFile(const DirectoryAddress& file, QString& error) const override;
	bool writeFile(const DirectoryAddress& file, const QByteArray& data,
		QString& error) override;
	bool createDirectory(const DirectoryAddress& directory, QString& error) override;
	bool remove(const DirectoryAddress& address, QString& error) override;
	bool rename(const DirectoryAddress& address, const QString& newName,
		QString& error) override;
	bool isWritable(const DirectoryAddress& directory) const override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
