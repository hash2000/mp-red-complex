#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_data_node.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_clipboard.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_view.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_widget.h"
#include "basewidgets/mock_lazy_tree_provider.h"

#include <QApplication>
#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QStandardItemModel>
#include <QToolButton>
#include <QtTest/QtTest>

#include <memory>

namespace {

/// Идентификатор узла в тестах — qint64, как его отдают поставщики на SQLite.
QVariant nodeId(qint64 value) {
	return QVariant::fromValue(value);
}

/// Свойство узла из JSON буфера обмена.
LazyTreeNodeClipboard::Property clipboardProperty(const QVariant& value,
	const QStringList& mimeTypes) {
	LazyTreeNodeClipboard::Property property;
	property.value = value;
	property.mimeTypes = mimeTypes;
	return property;
}

/// JSON узла из буфера обмена (обёртка {"item": {...}}).
QJsonObject clipboardJson() {
	const auto text = QGuiApplication::clipboard()->text();
	return QJsonDocument::fromJson(text.toUtf8()).object();
}

} // namespace

class TestLazyTreeWidget : public QObject {
	Q_OBJECT
private slots:
	void init();
	void cleanup();

	void loadsRootsOnCreation();
	void addNodeThroughToolbar();
	void searchSwitchesViewsAndBack();
	void emptySearchReturnsToNormalView();
	void deleteRemovesNode();
	void refreshAllReloadsRoots();
	void refreshNodeReloadsChildren();
	void updateNodeRenamesItem();
	void selectionChangedIsForwarded();
	void searchErrorIsForwarded();
	void exposesNamedControls();

	// Копирование и вставка узлов.
	void copyNodePutsJsonToClipboard();
	void canPasteNodeReflectsClipboard();
	void pasteNodeDuplicatesRecordUnderParent();
	void pasteWithChildrenKeepsHierarchy();
	void pasteNodeWithoutIdCreatesNamedNode();
	void pasteWithoutIdAndNameStartsEditing();
	void pasteIntoNodeOverwritesProperties();

private:
	LazyTreeWidget* widget() const {
		return _widget.get();
	}

	MockLazyTreeProvider* provider() const {
		return _provider.get();
	}

	QStandardItemModel* model() const {
		return qobject_cast<QStandardItemModel*>(_widget->treeView()->model());
	}

	QToolButton* button(const char* name) const {
		return _widget->findChild<QToolButton*>(QString::fromLatin1(name));
	}

	std::unique_ptr<MockLazyTreeProvider> _provider;
	std::unique_ptr<LazyTreeWidget> _widget;
};

void TestLazyTreeWidget::init() {
	_provider = std::make_unique<MockLazyTreeProvider>();
	_provider->setChildren(QVariant(), {});
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());
	_widget->resize(400, 600);
	_widget->show();
	QCoreApplication::processEvents();
}

void TestLazyTreeWidget::cleanup() {
	_widget.reset();
	_provider.reset();
}

void TestLazyTreeWidget::loadsRootsOnCreation() {
	auto node = makeLazyTestNode(1, QVariant(), QStringLiteral("Узел"));
	markLeafTestNode(node);
	_provider->setChildren(QVariant(), { node });
	_provider->getCalls.clear();

	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	QCOMPARE(model()->invisibleRootItem()->rowCount(), 1);
	QCOMPARE(model()->invisibleRootItem()->child(0)->text(), QStringLiteral("Узел"));
	QCOMPARE(_provider->getCalls.size(), 1);
}

void TestLazyTreeWidget::addNodeThroughToolbar() {
	auto* addButton = button("LazyTreeAddButton");
	QVERIFY(addButton);
	addButton->click();
	QCoreApplication::processEvents();

	auto* editor = _widget->treeView()->viewport()->findChild<QLineEdit*>();
	QVERIFY(editor);
	editor->setText(QStringLiteral("Пункт"));
	QTest::keyClick(editor, Qt::Key_Return);
	QCoreApplication::processEvents();

	QCOMPARE(_provider->addedNodes.size(), 1);
	QCOMPARE(model()->invisibleRootItem()->rowCount(), 1);
	QCOMPARE(model()->invisibleRootItem()->child(0)->text(), QStringLiteral("Пункт"));
}

void TestLazyTreeWidget::searchSwitchesViewsAndBack() {
	auto result = makeLazyTestNode(1, QVariant(), QStringLiteral("Найден"));
	markLeafTestNode(result);
	_provider->searchResult = { result };

	_widget->searchLineEdit()->setText(QStringLiteral("най"));
	QTRY_COMPARE(_provider->searchCalls.size(), 1);

	QVERIFY(_widget->isSearchMode());
	QCOMPARE(_widget->searchView()->model()->rowCount(), 1);

	auto* backButton = button("LazyTreeBackButton");
	QVERIFY(backButton);
	backButton->click();
	QCoreApplication::processEvents();

	QVERIFY(!_widget->isSearchMode());
}

void TestLazyTreeWidget::emptySearchReturnsToNormalView() {
	_widget->searchLineEdit()->setText(QStringLiteral("най"));
	QTRY_VERIFY(_widget->isSearchMode());

	_widget->searchLineEdit()->setText(QString());
	QCoreApplication::processEvents();

	QVERIFY(!_widget->isSearchMode());
}

void TestLazyTreeWidget::deleteRemovesNode() {
	auto node = makeLazyTestNode(1, QVariant(), QStringLiteral("Узел"));
	markLeafTestNode(node);
	_provider->setChildren(QVariant(), { node });
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());
	_widget->setConfirmDelete(false);

	_widget->treeView()->setCurrentIndex(model()->index(0, 0));
	button("LazyTreeDeleteButton")->click();
	QCoreApplication::processEvents();

	QCOMPARE(_provider->removedIds.size(), 1);
	QCOMPARE(model()->invisibleRootItem()->rowCount(), 0);
}

void TestLazyTreeWidget::refreshAllReloadsRoots() {
	const int callsBefore = _provider->getCalls.size();
	_widget->refreshAll();

	QCOMPARE(_provider->getCalls.size(), callsBefore + 1);
}

void TestLazyTreeWidget::refreshNodeReloadsChildren() {
	auto root = makeLazyTestNode(1, QVariant(), QStringLiteral("Корень"));
	markLazyTestNode(root);
	_provider->setChildren(QVariant(), { root });

	auto child = makeLazyTestNode(11, 1, QStringLiteral("Ребёнок"));
	markLeafTestNode(child);
	_provider->setChildren(root->id(), { child });

	_widget = std::make_unique<LazyTreeWidget>(_provider.get());
	_widget->treeView()->setCurrentIndex(model()->index(0, 0));

	button("LazyTreeRefreshButton")->click();
	QCoreApplication::processEvents();

	QCOMPARE(model()->invisibleRootItem()->child(0)->rowCount(), 1);
	QCOMPARE(model()->invisibleRootItem()->child(0)->child(0)->text(), QStringLiteral("Ребёнок"));
	QVERIFY(!_widget->treeView()->isDummyItem(model()->invisibleRootItem()->child(0)->child(0)));
}

void TestLazyTreeWidget::updateNodeRenamesItem() {
	auto node = makeLazyTestNode(1, QVariant(), QStringLiteral("Старое"));
	markLeafTestNode(node);
	_provider->setChildren(QVariant(), { node });
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	node->setName(QStringLiteral("Новое"));
	QVERIFY(_widget->updateNode(node->id(), node));

	QCOMPARE(_provider->updatedNodes.size(), 1);
	QCOMPARE(model()->invisibleRootItem()->child(0)->text(), QStringLiteral("Новое"));
}

void TestLazyTreeWidget::selectionChangedIsForwarded() {
	auto node = makeLazyTestNode(1, QVariant(), QStringLiteral("Узел"));
	markLeafTestNode(node);
	_provider->setChildren(QVariant(), { node });
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	int selected = 0;
	connect(_widget.get(), &LazyTreeWidget::selectionChanged, this,
		[&selected](const LazyTreeNodePtr& value) {
			if (value) {
				selected++;
			}
		});

	_widget->treeView()->setCurrentIndex(model()->index(0, 0));
	QCoreApplication::processEvents();

	QCOMPARE(selected, 1);
}

void TestLazyTreeWidget::searchErrorIsForwarded() {
	_provider->failSearch = true;

	int errors = 0;
	connect(_widget.get(), &LazyTreeWidget::errorOccurred, this, [&errors](const QString&) {
		errors++;
	});

	_widget->searchLineEdit()->setText(QStringLiteral("ошибка"));
	QTRY_COMPARE(_provider->searchCalls.size(), 1);
	QTRY_COMPARE(errors, 1);
}

void TestLazyTreeWidget::exposesNamedControls() {
	QVERIFY(_widget->searchLineEdit());
	QCOMPARE(_widget->searchLineEdit()->objectName(), QStringLiteral("LazyTreeSearchEdit"));
	QVERIFY(_widget->treeView());
	QCOMPARE(_widget->treeView()->objectName(), QStringLiteral("LazyTreeView"));
	QVERIFY(_widget->searchView());
	QVERIFY(button("LazyTreeAddButton"));
	QVERIFY(button("LazyTreeDeleteButton"));
	QVERIFY(button("LazyTreeEditButton"));
	QVERIFY(button("LazyTreeRefreshButton"));
	QVERIFY(button("LazyTreeBackButton"));
}

void TestLazyTreeWidget::copyNodePutsJsonToClipboard() {
	QGuiApplication::clipboard()->clear();

	auto node = makeLazyTestNode(nodeId(1), QVariant(), QStringLiteral("Узел"));
	markLeafTestNode(node);
	_provider->setChildren(QVariant(), { node });
	_provider->registerNode(node);
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	QVERIFY(_widget->copyNodeToClipboard(node->id()));

	const auto item = clipboardJson().value(QStringLiteral("item")).toObject();
	QCOMPARE(item.value(QStringLiteral("id")).toVariant().toLongLong(), qint64(1));
	QCOMPARE(item.value(QStringLiteral("name")).toString(), QStringLiteral("Узел"));
	// Параметры намеренно пусты: при вставке запись дублируется по id.
	QVERIFY(item.value(QStringLiteral("properties")).toObject().isEmpty());
	QVERIFY(_widget->canPasteNode());
}

void TestLazyTreeWidget::canPasteNodeReflectsClipboard() {
	QGuiApplication::clipboard()->clear();
	QGuiApplication::clipboard()->setText(QStringLiteral("обычный текст"));
	QVERIFY(!_widget->canPasteNode());

	QGuiApplication::clipboard()->setText(QStringLiteral("{\"item\":{\"name\":\"Узел\"}}"));
	QVERIFY(_widget->canPasteNode());
}

void TestLazyTreeWidget::pasteNodeDuplicatesRecordUnderParent() {
	auto parent = makeLazyTestNode(nodeId(1), QVariant(), QStringLiteral("Родитель"));
	markLazyTestNode(parent);
	auto source = makeLazyTestNode(nodeId(2), QVariant(), QStringLiteral("Источник"));
	markLeafTestNode(source);
	source->setProperty(QStringLiteral("key"), QStringLiteral("значение"));
	source->setPropertyMimeTypes(QStringLiteral("key"), { QStringLiteral("text/plain") });

	_provider->setChildren(QVariant(), { parent, source });
	_provider->setChildren(parent->id(), {});
	_provider->registerNodes({ parent, source });
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	QVERIFY(_widget->copyNodeToClipboard(source->id()));

	LazyTreeNodePtr created;
	QVERIFY(_widget->pasteNodeFromClipboard(parent->id(), /*withChildren*/ false, &created));
	QVERIFY(created);

	// Запись продублирована со всеми параметрами и новым родителем.
	QCOMPARE(created->parentId().toLongLong(), qint64(1));
	QCOMPARE(created->name(), QStringLiteral("Источник"));
	QCOMPARE(created->properties().value(QStringLiteral("key")).toString(),
		QStringLiteral("значение"));
	QCOMPARE(created->propertyMimeTypes(QStringLiteral("key")),
		QStringList({ QStringLiteral("text/plain") }));
	QCOMPARE(_provider->addedNodes.size(), 1);

	// Новый узел сразу появился в дереве под выбранным узлом.
	auto* parentItem = _widget->treeView()->findNode(parent->id());
	QVERIFY(parentItem);
	QCOMPARE(parentItem->rowCount(), 1);
	QCOMPARE(parentItem->child(0)->text(), QStringLiteral("Источник"));
}

void TestLazyTreeWidget::pasteWithChildrenKeepsHierarchy() {
	auto parent = makeLazyTestNode(nodeId(1), QVariant(), QStringLiteral("Родитель"));
	markLazyTestNode(parent);
	auto source = makeLazyTestNode(nodeId(2), QVariant(), QStringLiteral("Ветка"));
	markLazyTestNode(source);
	auto child = makeLazyTestNode(nodeId(3), nodeId(2), QStringLiteral("Ребёнок"));
	markLazyTestNode(child);
	auto grandchild = makeLazyTestNode(nodeId(4), nodeId(3), QStringLiteral("Внук"));
	markLeafTestNode(grandchild);

	_provider->setChildren(QVariant(), { parent, source });
	_provider->setChildren(parent->id(), {});
	_provider->setChildren(source->id(), { child });
	_provider->setChildren(child->id(), { grandchild });
	_provider->registerNodes({ parent, source, child, grandchild });
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	QVERIFY(_widget->copyNodeToClipboard(source->id()));

	LazyTreeNodePtr created;
	QVERIFY(_widget->pasteNodeFromClipboard(parent->id(), /*withChildren*/ true, &created));
	QVERIFY(created);

	// Иерархия копии повторяет исходную ветку.
	const auto children = created->children();
	QVERIFY(children.has_value());
	QCOMPARE(int(children->size()), 1);
	const auto copiedChild = children->front();
	QCOMPARE(copiedChild->name(), QStringLiteral("Ребёнок"));
	QCOMPARE(copiedChild->parentId(), created->id());

	const auto grandchildren = copiedChild->children();
	QVERIFY(grandchildren.has_value());
	QCOMPARE(int(grandchildren->size()), 1);
	QCOMPARE(grandchildren->front()->name(), QStringLiteral("Внук"));

	// В дереве новая ветка видна целиком и остаётся закрытой.
	auto* createdItem = _widget->treeView()->findNode(created->id());
	QVERIFY(createdItem);
	QCOMPARE(createdItem->rowCount(), 1);
	QCOMPARE(createdItem->child(0)->rowCount(), 1);
	QVERIFY(!_widget->treeView()->isExpanded(createdItem->index()));
}

void TestLazyTreeWidget::pasteNodeWithoutIdCreatesNamedNode() {
	QGuiApplication::clipboard()->clear();

	LazyTreeNodeClipboard::Item item;
	item.name = QStringLiteral("Из буфера");
	item.properties.insert(QStringLiteral("param"),
		clipboardProperty(QStringLiteral("текст"), { QStringLiteral("text/plain") }));
	QVERIFY(LazyTreeNodeClipboard::copyToClipboard(item));

	_provider->setChildren(QVariant(), {});
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	LazyTreeNodePtr created;
	QVERIFY(_widget->pasteNodeFromClipboard(QVariant(), /*withChildren*/ false, &created));
	QVERIFY(created);
	QCOMPARE(created->name(), QStringLiteral("Из буфера"));
	QCOMPARE(created->properties().value(QStringLiteral("param")).toString(),
		QStringLiteral("текст"));
	QCOMPARE(model()->invisibleRootItem()->rowCount(), 1);
	QCOMPARE(model()->invisibleRootItem()->child(0)->text(), QStringLiteral("Из буфера"));
}

void TestLazyTreeWidget::pasteWithoutIdAndNameStartsEditing() {
	QGuiApplication::clipboard()->clear();

	LazyTreeNodeClipboard::Item item;
	item.properties.insert(QStringLiteral("param"),
		clipboardProperty(QStringLiteral("значение"), { QStringLiteral("text/plain") }));
	QVERIFY(LazyTreeNodeClipboard::copyToClipboard(item));

	_provider->setChildren(QVariant(), {});
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());

	QVERIFY(_widget->pasteNodeFromClipboard(QVariant(), /*withChildren*/ false));
	// Узел не записан в базу, пока не введено имя.
	QCOMPARE(_provider->addedNodes.size(), 0);

	auto* editor = _widget->treeView()->viewport()->findChild<QLineEdit*>();
	QVERIFY(editor);
	editor->setText(QStringLiteral("Добавленный"));
	QTest::keyClick(editor, Qt::Key_Return);
	QCoreApplication::processEvents();

	// Введённое имя сохраняет узел вместе с параметрами из буфера.
	QCOMPARE(_provider->addedNodes.size(), 1);
	QCOMPARE(_provider->addedNodes.first()->properties()
		.value(QStringLiteral("param")).toString(), QStringLiteral("значение"));
	QCOMPARE(model()->invisibleRootItem()->child(0)->text(), QStringLiteral("Добавленный"));
}

void TestLazyTreeWidget::pasteIntoNodeOverwritesProperties() {
	QGuiApplication::clipboard()->clear();

	auto target = makeLazyTestNode(nodeId(1), QVariant(), QStringLiteral("Цель"));
	markLeafTestNode(target);
	target->setProperty(QStringLiteral("old"), QStringLiteral("1"));
	target->setProperty(QStringLiteral("keep"), QStringLiteral("2"));
	_provider->setChildren(QVariant(), { target });
	_provider->registerNode(target);
	_widget = std::make_unique<LazyTreeWidget>(_provider.get());
	_widget->setConfirmOverwrite(false);

	LazyTreeNodeClipboard::Item item;
	item.name = QStringLiteral("Новое имя");
	item.properties.insert(QStringLiteral("keep"),
		clipboardProperty(QStringLiteral("новое"), { QStringLiteral("text/plain") }));
	item.properties.insert(QStringLiteral("added"),
		clipboardProperty(7, { QStringLiteral("application/x-integer") }));
	QVERIFY(LazyTreeNodeClipboard::copyToClipboard(item));

	QVERIFY(_widget->pasteIntoNode(target->id()));

	// Данные узла перезаписаны, идентификатор и родитель не изменились.
	QCOMPARE(target->id().toLongLong(), qint64(1));
	QVERIFY(!target->parentId().isValid() || target->parentId().isNull());
	QCOMPARE(target->name(), QStringLiteral("Новое имя"));
	QVERIFY(!target->properties().contains(QStringLiteral("old")));
	QCOMPARE(target->properties().value(QStringLiteral("keep")).toString(),
		QStringLiteral("новое"));
	QCOMPARE(target->properties().value(QStringLiteral("added")).toInt(), 7);
	QCOMPARE(model()->invisibleRootItem()->child(0)->text(), QStringLiteral("Новое имя"));
}

QTEST_MAIN(TestLazyTreeWidget)
#include "test_lazy_tree_widget.moc"
