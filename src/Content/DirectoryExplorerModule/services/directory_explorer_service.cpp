#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"

#include "Content/DirectoryExplorerModule/services/sources/file_directory_source.h"
#include "Content/DirectoryExplorerModule/services/sources/http_directory_source.h"
#include "Content/DirectoryExplorerModule/services/sources/zip_directory_source.h"

#include <algorithm>

DirectoryExplorerService::DirectoryExplorerService() {
	registerSource(std::make_unique<FileDirectorySource>());
	registerSource(std::make_unique<ZipDirectorySource>());
	registerSource(std::make_unique<HttpDirectorySource>());
}

DirectoryExplorerService::~DirectoryExplorerService() = default;

void DirectoryExplorerService::registerSource(std::unique_ptr<IDirectorySource> source) {
	if (!source) {
		return;
	}

	_sources.push_back(std::move(source));
}

IDirectorySource* DirectoryExplorerService::sourceFor(const DirectoryAddress& address) const {
	for (const auto& source : _sources) {
		if (source && source->canHandle(address)) {
			return source.get();
		}
	}

	return nullptr;
}

void DirectoryExplorerService::fail(const QString& message, QString& error) const {
	error = message;
	_lastError = message;
}

std::optional<DirectoryAddress> DirectoryExplorerService::resolve(const QString& text,
	const DirectoryAddress& base, QString* error) const {
	const auto address = DirectoryAddress::parse(text, base);
	if (!address) {
		if (error) {
			*error = QStringLiteral("Некорректный адрес: «%1»").arg(text);
		}
		return std::nullopt;
	}

	if (!sourceFor(*address)) {
		if (error) {
			*error = QStringLiteral("Источник не поддерживает адрес: %1")
				.arg(address->toString());
		}
		return std::nullopt;
	}

	return address;
}

DirectoryAddress DirectoryExplorerService::home() const {
	return DirectoryAddress::home();
}

DirectoryAddress DirectoryExplorerService::root() const {
	return DirectoryAddress::root();
}

DirectoryEntryList DirectoryExplorerService::list(const DirectoryAddress& directory,
	QString& error) const {
	error.clear();
	auto* source = sourceFor(directory);
	if (!source) {
		fail(QStringLiteral("Нет источника для адреса: %1").arg(directory.toString()), error);
		return {};
	}

	auto entries = source->list(directory, error);
	if (!error.isEmpty()) {
		_lastError = error;
		return {};
	}

	std::stable_sort(entries.begin(), entries.end(),
		[](const DirectoryEntry& left, const DirectoryEntry& right) {
			if (left.isDirectory != right.isDirectory) {
				return left.isDirectory;
			}
			return QString::localeAwareCompare(left.name, right.name) < 0;
		});

	return entries;
}

std::optional<DirectoryEntry> DirectoryExplorerService::stat(
	const DirectoryAddress& address, QString& error) const {
	error.clear();
	auto* source = sourceFor(address);
	if (!source) {
		fail(QStringLiteral("Нет источника для адреса: %1").arg(address.toString()), error);
		return std::nullopt;
	}

	auto entry = source->stat(address, error);
	if (!entry) {
		_lastError = error;
	}
	return entry;
}

bool DirectoryExplorerService::exists(const DirectoryAddress& address) const {
	QString error;
	return stat(address, error).has_value();
}

QByteArray DirectoryExplorerService::readFile(const DirectoryAddress& file,
	QString& error) const {
	error.clear();
	auto* source = sourceFor(file);
	if (!source) {
		fail(QStringLiteral("Нет источника для адреса: %1").arg(file.toString()), error);
		return {};
	}

	const auto data = source->readFile(file, error);
	if (!error.isEmpty()) {
		_lastError = error;
	}
	return data;
}

bool DirectoryExplorerService::writeFile(const DirectoryAddress& file,
	const QByteArray& data, QString& error) {
	error.clear();
	auto* source = sourceFor(file);
	if (!source) {
		fail(QStringLiteral("Нет источника для адреса: %1").arg(file.toString()), error);
		return false;
	}

	if (!source->writeFile(file, data, error)) {
		_lastError = error;
		return false;
	}
	return true;
}

bool DirectoryExplorerService::createDirectory(const DirectoryAddress& directory,
	QString& error) {
	error.clear();
	auto* source = sourceFor(directory);
	if (!source) {
		fail(QStringLiteral("Нет источника для адреса: %1").arg(directory.toString()), error);
		return false;
	}

	if (!source->createDirectory(directory, error)) {
		_lastError = error;
		return false;
	}
	return true;
}

bool DirectoryExplorerService::remove(const DirectoryAddress& address, QString& error) {
	error.clear();
	auto* source = sourceFor(address);
	if (!source) {
		fail(QStringLiteral("Нет источника для адреса: %1").arg(address.toString()), error);
		return false;
	}

	if (!source->remove(address, error)) {
		_lastError = error;
		return false;
	}
	return true;
}

bool DirectoryExplorerService::rename(const DirectoryAddress& address,
	const QString& newName, QString& error) {
	error.clear();
	auto* source = sourceFor(address);
	if (!source) {
		fail(QStringLiteral("Нет источника для адреса: %1").arg(address.toString()), error);
		return false;
	}

	if (!source->rename(address, newName, error)) {
		_lastError = error;
		return false;
	}
	return true;
}

bool DirectoryExplorerService::isWritable(const DirectoryAddress& directory) const {
	auto* source = sourceFor(directory);
	return source && source->isWritable(directory);
}

bool DirectoryExplorerService::copyEntry(IDirectorySource& source,
	const DirectoryAddress& from, IDirectorySource& target,
	const DirectoryAddress& to, QString& error) {
	const auto entry = source.stat(from, error);
	if (!entry) {
		return false;
	}

	if (entry->isDirectory) {
		if (!target.createDirectory(to, error)) {
			return false;
		}

		const auto children = source.list(from, error);
		if (!error.isEmpty()) {
			return false;
		}

		for (const auto& child : children) {
			if (!copyEntry(source, child.address, target, to.child(child.name), error)) {
				return false;
			}
		}

		return true;
	}

	const auto data = source.readFile(from, error);
	if (!error.isEmpty()) {
		return false;
	}

	return target.writeFile(to, data, error);
}

bool DirectoryExplorerService::copy(const DirectoryAddress& sourceAddress,
	const DirectoryAddress& targetDirectory, bool overwrite, QString& error) {
	error.clear();
	_lastError.clear();

	auto* source = sourceFor(sourceAddress);
	auto* target = sourceFor(targetDirectory);
	if (!source || !target) {
		fail(QStringLiteral("Нет источника для копирования: %1")
			.arg(!source ? sourceAddress.toString() : targetDirectory.toString()), error);
		return false;
	}

	const auto entry = source->stat(sourceAddress, error);
	if (!entry) {
		_lastError = error;
		return false;
	}

	if (entry->isDirectory) {
		auto current = std::optional<DirectoryAddress>(targetDirectory);
		while (current) {
			if (*current == sourceAddress) {
				fail(QStringLiteral("Нельзя скопировать каталог внутрь себя: %1")
					.arg(sourceAddress.displayPath()), error);
				return false;
			}
			current = current->parent();
		}
	}

	const auto destination = targetDirectory.child(entry->name);
	if (destination == sourceAddress) {
		fail(QStringLiteral("Источник и назначение совпадают: %1")
			.arg(sourceAddress.displayPath()), error);
		return false;
	}

	if (exists(destination)) {
		if (!overwrite) {
			fail(QStringLiteral("Элемент уже существует: %1")
				.arg(destination.displayPath()), error);
			return false;
		}

		if (!remove(destination, error)) {
			return false;
		}
	}

	if (source == target) {
		QString nativeError;
		if (source->copyRecursive(sourceAddress, destination, nativeError)) {
			if (!nativeError.isEmpty()) {
				fail(nativeError, error);
				return false;
			}
			return true;
		}
	}

	if (!copyEntry(*source, sourceAddress, *target, destination, error)) {
		_lastError = error;
		return false;
	}

	return true;
}

bool DirectoryExplorerService::move(const DirectoryAddress& sourceAddress,
	const DirectoryAddress& targetDirectory, bool overwrite, QString& error) {
	if (!copy(sourceAddress, targetDirectory, overwrite, error)) {
		return false;
	}

	if (!remove(sourceAddress, error)) {
		return false;
	}

	return true;
}

QStringList DirectoryExplorerService::schemes() const {
	QStringList result = {
		QStringLiteral("file"),
		QStringLiteral("lan"),
		QStringLiteral("zip"),
		QStringLiteral("http"),
		QStringLiteral("https"),
	};

	for (const auto& source : _sources) {
		if (!source) {
			continue;
		}

		const auto scheme = source->scheme();
		if (!result.contains(scheme)) {
			result.append(scheme);
		}
	}

	return result;
}

QString DirectoryExplorerService::lastError() const {
	return _lastError;
}
