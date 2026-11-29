#pragma once
#include "Content/DirectoryExplorerModule/services/i_directory_source.h"

#include <memory>

/// Каталог на web-сервере (http/https, только чтение).
///
/// Список берётся из HTML-страницы каталога: поддерживаются автоиндексы
/// Apache/nginx и похожие страницы со ссылками. Адрес каталога должен
/// заканчиваться слэшем в исходной странице — относительные ссылки
/// разрешаются от него. Файлы читаются запросом GET.
class HttpDirectorySource final : public IDirectorySource {
public:
	HttpDirectorySource();
	~HttpDirectorySource() override;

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
