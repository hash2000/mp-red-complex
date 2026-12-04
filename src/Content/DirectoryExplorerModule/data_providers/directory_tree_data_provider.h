#pragma once
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Libs/BaseWidgets/tree_view/drill_down/i_drill_down_tree_data_provider.h"

#include <QString>
#include <QVariant>

class DirectoryExplorerService;

/// Поставщик уровней каталога для DrillDownTree.
///
/// Идентификатор уровня — канонический DirectoryAddress::toString().
/// Скрытые элементы отбрасываются, пока панель не попросит их показать.
///
/// Результаты поиска — отдельный синтетический уровень (`search://N`):
/// он показывает только найденные элементы, а «вверх» возвращает в каталог,
/// где искали.
class DirectoryTreeDataProvider final : public IDrillDownTreeDataProvider {
public:
	explicit DirectoryTreeDataProvider(DirectoryExplorerService* service);
	~DirectoryTreeDataProvider() override;

	void setShowHidden(bool showHidden);
	bool showHidden() const;

	/// Показать результаты поиска отдельным уровнем.
	/// `levelId` — адрес поиска (`search://...`), `parentId` — уровень, в
	/// который возвращает Backspace.
	void setSearchResults(const QString& levelId, const QString& label,
		const DirectoryEntryList& entries, const QVariant& parentId);
	void clearSearchResults();
	bool isSearchLevel(const QVariant& levelId) const;
	QVariant searchLevelId() const;

	TreeNodePtr level(const QVariant& levelId) const override;
	TreeNodeList children(const QVariant& levelId) const override;
	QString lastError() const override;

private:
	DirectoryExplorerService* _service = nullptr;
	bool _showHidden = false;
	mutable QString _lastError;

	QVariant _searchLevelId;
	QString _searchLabel;
	QVariant _searchParentId;
	TreeNodeList _searchNodes;
};
