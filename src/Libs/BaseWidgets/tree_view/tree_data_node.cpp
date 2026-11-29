#include "Libs/BaseWidgets/tree_view/tree_data_node.h"

#include <QSet>
#include <QVariantMap>

class TreeDataNode::Private {
public:
	QVariant id;
	QVariant parentId;
	QString name;
	bool expanded = false;
	QVariantMap properties;
	QHash<QString, QStringList> propertyMimeTypes;
	std::optional<TreeNodeList> children;
};

TreeDataNode::TreeDataNode()
	: d(std::make_unique<Private>()) {
}

TreeDataNode::TreeDataNode(QVariant id, QVariant parentId, QString name)
	: d(std::make_unique<Private>()) {
	d->id = std::move(id);
	d->parentId = std::move(parentId);
	d->name = std::move(name);
}

TreeDataNode::~TreeDataNode() = default;

void TreeDataNode::setId(QVariant id) {
	d->id = std::move(id);
}

QVariant TreeDataNode::id() const {
	return d->id;
}

void TreeDataNode::setParentId(QVariant parentId) {
	d->parentId = std::move(parentId);
}

QVariant TreeDataNode::parentId() const {
	return d->parentId;
}

void TreeDataNode::setName(const QString& name) {
	d->name = name;
}

QString TreeDataNode::name() const {
	return d->name;
}

void TreeDataNode::setExpanded(bool value) {
	d->expanded = value;
}

bool TreeDataNode::expanded() const {
	return d->expanded;
}

void TreeDataNode::appendChild(const TreeNodePtr& ch) {
	if (!ch) {
		return;
	}

	if (!d->children.has_value()) {
		d->children = TreeNodeList();
	}

	d->children->push_back(ch);
}

void TreeDataNode::setChildren(const TreeNodeList& ch) {
	d->children = ch;
}

void TreeDataNode::clearChildren() {
	d->children = std::nullopt;
}

std::optional<TreeNodeList> TreeDataNode::children() const {
	return d->children;
}

QVariantMap TreeDataNode::properties() const {
	return d->properties;
}

bool TreeDataNode::setProperty(const QString& name, const QVariant& value) {
	if (name.isEmpty()) {
		return false;
	}

	d->properties.insert(name, value);
	return true;
}

bool TreeDataNode::removeProperty(const QString& name) {
	if (name.isEmpty()) {
		return false;
	}

	d->propertyMimeTypes.remove(name);
	return d->properties.remove(name) > 0;
}

QStringList TreeDataNode::propertyMimeTypes(const QString& name) const {
	return d->propertyMimeTypes.value(name);
}

bool TreeDataNode::setPropertyMimeTypes(const QString& name, const QStringList& mimeTypes) {
	if (name.isEmpty()) {
		return false;
	}

	QStringList normalized;
	QSet<QString> seen;
	for (const auto& mimeType : mimeTypes) {
		const auto trimmed = mimeType.trimmed();
		if (trimmed.isEmpty() || seen.contains(trimmed)) {
			continue;
		}

		seen.insert(trimmed);
		normalized.append(trimmed);
	}

	if (normalized.isEmpty()) {
		d->propertyMimeTypes.remove(name);
	}
	else {
		d->propertyMimeTypes.insert(name, normalized);
	}

	return true;
}

QHash<QString, QStringList> TreeDataNode::propertyMimeTypes() const {
	return d->propertyMimeTypes;
}
