#pragma once
#include "Libs/BaseWidgets/tree_view/drill_down/i_drill_down_tree_data_provider.h"

#include <QString>

class DirectoryExplorerService;

/// Поставщик уровней каталога для DrillDownTree.
///
/// Идентификатор уровня — канонический DirectoryAddress::toString().
/// Скрытые элементы отбрасываются, пока панель не попросит их показать.
class DirectoryTreeDataProvider final : public IDrillDownTreeDataProvider {
public:
	explicit DirectoryTreeDataProvider(DirectoryExplorerService* service);
	~DirectoryTreeDataProvider() override;

	void setShowHidden(bool showHidden);
	bool showHidden() const;

	TreeNodePtr level(const QVariant& levelId) const override;
	TreeNodeList children(const QVariant& levelId) const override;
	QString lastError() const override;

private:
	DirectoryExplorerService* _service = nullptr;
	bool _showHidden = false;
	mutable QString _lastError;
};
