#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <memory>

/// Универсальная реализация ITreeNode.
///
/// Используется поставщиками данных, которым не нужны собственные поля:
/// идентификатор, имя, родитель, флаг раскрытия, дети и JSON-свойства.
class TreeDataNode : public ITreeNode {
public:
	TreeDataNode();
	explicit TreeDataNode(QVariant id, QVariant parentId = {}, QString name = {});
	~TreeDataNode() override;

	void setId(QVariant id) override;
	QVariant id() const override;
	void setParentId(QVariant parentId) override;
	QVariant parentId() const override;
	void setName(const QString& name) override;
	QString name() const override;
	void setExpanded(bool value) override;
	bool expanded() const override;

	void appendChild(const TreeNodePtr& ch) override;
	void setChildren(const TreeNodeList& ch) override;
	void clearChildren() override;
	std::optional<TreeNodeList> children() const override;

	QVariantMap properties() const override;
	bool setProperty(const QString& name, const QVariant& value) override;
	bool removeProperty(const QString& name) override;
	QStringList propertyMimeTypes(const QString& name) const override;
	bool setPropertyMimeTypes(const QString& name, const QStringList& mimeTypes) override;
	QHash<QString, QStringList> propertyMimeTypes() const override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
