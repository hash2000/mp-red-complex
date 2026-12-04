#include "Content/DirectoryExplorerModule/data_providers/directory_tree_data_provider.h"
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Libs/BaseWidgets/tree_view/tree_data_node.h"

#include <QDateTime>
#include <QFileInfo>
#include <QVariantMap>

namespace {

QString glyphForEntry(const DirectoryEntry& entry) {
	if (entry.isDirectory) {
		return QStringLiteral("📁");
	}

	const auto suffix = QFileInfo(entry.name).suffix().toLower();
	if (QStringList{ "png", "jpg", "jpeg", "gif", "webp", "bmp", "ico", "svg" }
		.contains(suffix)) {
		return QStringLiteral("🖼");
	}
	if (QStringList{ "mp3", "wav", "flac", "ogg", "m4a" }.contains(suffix)) {
		return QStringLiteral("🎵");
	}
	if (QStringList{ "mp4", "avi", "mkv", "mov", "webm" }.contains(suffix)) {
		return QStringLiteral("🎬");
	}
	if (QStringList{ "zip", "7z", "rar", "tar", "gz", "bz2", "xz" }.contains(suffix)) {
		return QStringLiteral("📦");
	}
	if (QStringList{ "pdf" }.contains(suffix)) {
		return QStringLiteral("📕");
	}
	if (QStringList{ "exe", "dll", "bat", "cmd", "msi" }.contains(suffix)) {
		return QStringLiteral("⚙");
	}
	if (QStringList{ "json", "yaml", "yml", "xml", "ini", "toml" }.contains(suffix)) {
		return QStringLiteral("🧾");
	}
	if (QStringList{ "cpp", "h", "hpp", "c", "cs", "py", "js", "ts", "lua", "sh" }
		.contains(suffix)) {
		return QStringLiteral("📜");
	}

	return QStringLiteral("📄");
}

QString modifiedText(const QDateTime& modified) {
	return modified.isValid() ? modified.toString(QStringLiteral("dd.MM.yyyy HH:mm"))
		: QString();
}

TreeNodePtr makeEntryNode(const DirectoryEntry& entry, const QString& levelId) {
	const auto parent = entry.address.parent();
	auto node = std::make_shared<TreeDataNode>(
		entry.address.toString(),
		parent.has_value() ? parent->toString() : levelId,
		entry.name);

	QVariantMap properties;
	properties.insert(DrillDownNodeProperty::isDirectory(), entry.isDirectory);
	properties.insert(QStringLiteral("size"), entry.size);
	properties.insert(DrillDownNodeProperty::sizeText(), directorySizeText(entry));
	properties.insert(QStringLiteral("modified"), entry.modified);
	properties.insert(DrillDownNodeProperty::modifiedText(), modifiedText(entry.modified));
	properties.insert(DrillDownNodeProperty::type(), entry.type);
	properties.insert(DrillDownNodeProperty::attributes(), directoryAttributesText(entry));
	properties.insert(QStringLiteral("isHidden"), entry.isHidden);
	properties.insert(QStringLiteral("isReadOnly"), entry.isReadOnly);
	properties.insert(QStringLiteral("isSymLink"), entry.isSymLink);
	properties.insert(QStringLiteral("address"), entry.address.toString());
	properties.insert(QStringLiteral("glyph"), glyphForEntry(entry));

	for (auto it = properties.cbegin(); it != properties.cend(); it++) {
		node->setProperty(it.key(), it.value());
	}

	return node;
}

} // namespace

DirectoryTreeDataProvider::DirectoryTreeDataProvider(DirectoryExplorerService* service)
	: _service(service) {
}

DirectoryTreeDataProvider::~DirectoryTreeDataProvider() = default;

void DirectoryTreeDataProvider::setShowHidden(bool showHidden) {
	_showHidden = showHidden;
}

bool DirectoryTreeDataProvider::showHidden() const {
	return _showHidden;
}

TreeNodePtr DirectoryTreeDataProvider::level(const QVariant& levelId) const {
	_lastError.clear();

	// Синтетический уровень результатов поиска: назад ведёт в каталог,
	// где искали.
	if (isSearchLevel(levelId)) {
		auto node = std::make_shared<TreeDataNode>(levelId.toString(),
			_searchParentId, _searchLabel);
		node->setProperty(DrillDownNodeProperty::isDirectory(), true);
		node->setProperty(DrillDownNodeProperty::type(), QStringLiteral("Поиск"));
		node->setProperty(QStringLiteral("glyph"), QStringLiteral("🔍"));
		return node;
	}

	const auto address = DirectoryAddress::parse(levelId.toString());
	if (!address) {
		_lastError = QStringLiteral("Некорректный адрес уровня: %1").arg(levelId.toString());
		return nullptr;
	}

	QString name;
	if (address->isDriveRoot()) {
		name = QStringLiteral("Компьютер");
	}
	else if (address->scheme() == DirectoryAddress::Scheme::Zip && address->isArchiveRoot()) {
		name = QFileInfo(address->archivePath()).fileName();
	}
	else {
		name = address->fileName();
	}

	if (name.isEmpty()) {
		name = address->displayPath();
	}

	const auto parent = address->parent();
	auto node = std::make_shared<TreeDataNode>(address->toString(),
		parent.has_value() ? parent->toString() : QString(), name);
	node->setProperty(DrillDownNodeProperty::isDirectory(), true);
	node->setProperty(DrillDownNodeProperty::type(), QStringLiteral("Папка"));
	node->setProperty(QStringLiteral("address"), address->toString());
	node->setProperty(QStringLiteral("glyph"), QStringLiteral("📂"));
	return node;
}

TreeNodeList DirectoryTreeDataProvider::children(const QVariant& levelId) const {
	_lastError.clear();

	if (isSearchLevel(levelId)) {
		return _searchNodes;
	}

	if (!_service) {
		_lastError = QStringLiteral("Сервис проводника недоступен");
		return {};
	}

	const auto address = DirectoryAddress::parse(levelId.toString());
	if (!address) {
		_lastError = QStringLiteral("Некорректный адрес каталога: %1").arg(levelId.toString());
		return {};
	}

	QString error;
	const auto entries = _service->list(*address, error);
	if (!error.isEmpty()) {
		_lastError = error;
		return {};
	}

	TreeNodeList nodes;
	nodes.reserve(entries.size());
	for (const auto& entry : entries) {
		if (entry.isHidden && !_showHidden) {
			continue;
		}

		nodes.push_back(makeEntryNode(entry, address->toString()));
	}

	return nodes;
}

void DirectoryTreeDataProvider::setSearchResults(const QString& levelId,
	const QString& label, const DirectoryEntryList& entries,
	const QVariant& parentId) {
	_searchLabel = label;
	_searchParentId = parentId;
	_searchLevelId = levelId;

	_searchNodes.clear();
	for (const auto& entry : entries) {
		_searchNodes.push_back(makeEntryNode(entry, _searchLevelId.toString()));
	}
}

void DirectoryTreeDataProvider::clearSearchResults() {
	_searchLevelId.clear();
	_searchLabel.clear();
	_searchParentId.clear();
	_searchNodes.clear();
}

bool DirectoryTreeDataProvider::isSearchLevel(const QVariant& levelId) const {
	return !_searchLevelId.isNull() && levelId == _searchLevelId;
}

QVariant DirectoryTreeDataProvider::searchLevelId() const {
	return _searchLevelId;
}

QString DirectoryTreeDataProvider::lastError() const {
	return _lastError;
}
