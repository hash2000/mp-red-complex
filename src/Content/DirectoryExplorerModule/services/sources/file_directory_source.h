#pragma once
#include "Content/DirectoryExplorerModule/services/i_directory_source.h"

class QFileInfo;

/// Локальная файловая система и сетевые папки.
///
/// Один источник обслуживает схемы `file` и `lan`: сетевой UNC-путь
/// (`lan://server/share`) отличается от локального только записью адреса,
/// операции над ним выполняет QFile/QDir.
class FileDirectorySource final : public IDirectorySource {
public:
	FileDirectorySource() = default;
	~FileDirectorySource() override = default;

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
	bool copyRecursive(const DirectoryAddress& from, const DirectoryAddress& to,
		QString& error) override;

private:
	static DirectoryEntry makeEntry(const DirectoryAddress& directory,
		const QFileInfo& info);
	static QString typeText(const QFileInfo& info);
	static QStringList attributesOf(const QFileInfo& info);
	static bool hasLocalPath(const DirectoryAddress& address, QString& error);
};
