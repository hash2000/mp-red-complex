#include <QtTest/QtTest>

#include "Content/DirectoryExplorerModule/data_providers/directory_tree_data_provider.h"
#include "Content/DirectoryExplorerModule/documents/dual_explorer_document.h"
#include "Content/DirectoryExplorerModule/documents/single_explorer_document.h"
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Content/DirectoryExplorerModule/widgets/dual_explorer_panel.h"
#include "Content/DirectoryExplorerModule/widgets/explorer_columns_editor.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>

#include <zlib.h>

#include <memory>

namespace {

quint32 entryCrc(const QByteArray& data) {
	return crc32(0, reinterpret_cast<const Bytef*>(data.constData()),
		static_cast<uInt>(data.size()));
}

void writeZipEntry(QDataStream& stream, const QString& name, const QByteArray& data,
	bool directory, quint32 localOffset) {
	Q_UNUSED(localOffset);
	const auto nameBytes = name.toUtf8();
	const auto crc = entryCrc(data);
	const quint16 flags = 0x0800;
	const quint16 method = 0;

	// Локальный заголовок.
	stream << quint32(0x04034b50);
	stream << quint16(20);
	stream << flags;
	stream << method;
	stream << quint16(0);
	stream << quint16(0);
	stream << quint32(crc);
	stream << quint32(data.size());
	stream << quint32(data.size());
	stream << quint16(nameBytes.size());
	stream << quint16(0);
	stream.writeRawData(nameBytes.constData(), nameBytes.size());
	if (!directory) {
		stream.writeRawData(data.constData(), data.size());
	}
}

bool writeStoredZip(const QString& path) {
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}

	QDataStream stream(&file);
	stream.setByteOrder(QDataStream::LittleEndian);

	struct Entry {
		QString name;
		QByteArray data;
		bool directory = false;
		quint32 offset = 0;
	};

	QList<Entry> entries = {
		{ QStringLiteral("docs/"), {}, true, 0 },
		{ QStringLiteral("docs/readme.txt"), QByteArrayLiteral("hello from zip"), false, 0 },
		{ QStringLiteral("root.txt"), QByteArrayLiteral("root"), false, 0 },
	};

	for (auto& entry : entries) {
		entry.offset = static_cast<quint32>(file.pos());
		writeZipEntry(stream, entry.name, entry.data, entry.directory, entry.offset);
	}

	const quint32 centralOffset = static_cast<quint32>(file.pos());
	for (const auto& entry : entries) {
		const auto nameBytes = entry.name.toUtf8();
		const auto crc = entryCrc(entry.data);
		stream << quint32(0x02014b50);
		stream << quint16(20);
		stream << quint16(20);
		stream << quint16(0x0800);
		stream << quint16(0);
		stream << quint16(0);
		stream << quint16(0);
		stream << quint32(crc);
		stream << quint32(entry.data.size());
		stream << quint32(entry.data.size());
		stream << quint16(nameBytes.size());
		stream << quint16(0);
		stream << quint16(0);
		stream << quint16(0);
		stream << quint16(0);
		stream << quint32(0);
		stream << quint32(entry.offset);
		stream.writeRawData(nameBytes.constData(), nameBytes.size());
	}

	const quint32 centralSize = static_cast<quint32>(file.pos() - centralOffset);
	stream << quint32(0x06054b50);
	stream << quint16(0);
	stream << quint16(0);
	stream << quint16(entries.size());
	stream << quint16(entries.size());
	stream << quint32(centralSize);
	stream << quint32(centralOffset);
	stream << quint16(0);

	return true;
}

} // namespace

class TestDirectoryExplorer : public QObject {
	Q_OBJECT

private slots:
	void testFileAddressParsing();
	void testRelativeAddress();
	void testZipAddress();
	void testHttpAddress();
	void testFileSourceOperations();
	void testZipSource();
	void testDrillDownNavigation();
	void testDrillDownKeyboard();
	void testDrillDownSorting();
	void testDrillDownIndexColumn();
	void testDrillDownContextMenu();
	void testEmptyAreaContextMenu();
	void testBreadCrumbsAndPanel();
	void testBreadCrumbsDrives();
	void testBreadCrumbsRemembersDrivePath();
	void testBreadCrumbsCollapseOnResize();
	void testExplorerHistory();
	void testDualExplorerDocument();
	void testExplorerDocumentContextVariables();
	void testExplorerColumnsSettings();
	void testSingleExplorerDocument();
	void testDocumentTabSwitching();
	void testNodeContextMenuClipboard();
	void testRibbonOverflow();
};

void TestDirectoryExplorer::testFileAddressParsing() {
#ifdef Q_OS_WIN
	const auto absolute = DirectoryAddress::parse(QStringLiteral("C:\\Windows\\System32"));
	QVERIFY(absolute.has_value());
	QCOMPARE(absolute->scheme(), DirectoryAddress::Scheme::File);
	QCOMPARE(absolute->path(), QStringLiteral("/C:/Windows/System32"));
	QCOMPARE(absolute->toString(), QStringLiteral("file:///C:/Windows/System32"));
	QCOMPARE(absolute->nativePath(), QStringLiteral("C:/Windows/System32"));

	const auto url = DirectoryAddress::parse(QStringLiteral("file:///D:/Data"));
	QVERIFY(url.has_value());
	QCOMPARE(url->path(), QStringLiteral("/D:/Data"));
	QCOMPARE(url->toString(), QStringLiteral("file:///D:/Data"));

	const auto localhost = DirectoryAddress::parse(QStringLiteral("file://localhost/C:/Data"));
	QVERIFY(localhost.has_value());
	QCOMPARE(localhost->nativePath(), QStringLiteral("C:/Data"));

	const auto slashDrive = DirectoryAddress::parse(QStringLiteral("/C:/Data"));
	QVERIFY(slashDrive.has_value());
	QCOMPARE(slashDrive->nativePath(), QStringLiteral("C:/Data"));

	const auto driveRoot = DirectoryAddress::parse(QStringLiteral("C:\\"));
	QVERIFY(driveRoot.has_value());
	QCOMPARE(driveRoot->path(), QStringLiteral("/C:/"));
	QCOMPARE(driveRoot->toString(), QStringLiteral("file:///C:/"));

	const auto parent = driveRoot->parent();
	QVERIFY(parent.has_value());
	QVERIFY(parent->isDriveRoot());
	QCOMPARE(parent->toString(), QStringLiteral("file:///"));
	QVERIFY(!parent->parent().has_value());
#endif

	const auto unc = DirectoryAddress::parse(QStringLiteral("\\\\server\\share\\docs"));
	QVERIFY(unc.has_value());
	QCOMPARE(unc->scheme(), DirectoryAddress::Scheme::File);
	QCOMPARE(unc->authority(), QStringLiteral("server"));
	QCOMPARE(unc->path(), QStringLiteral("/share/docs"));
	QCOMPARE(unc->toString(), QStringLiteral("file://server/share/docs"));

	const auto lan = DirectoryAddress::parse(QStringLiteral("lan://server/share/docs"));
	QVERIFY(lan.has_value());
	QCOMPARE(lan->scheme(), DirectoryAddress::Scheme::Lan);
	QCOMPARE(lan->toString(), QStringLiteral("lan://server/share/docs"));

	const auto net = DirectoryAddress::parse(QStringLiteral("net://server/share"));
	QVERIFY(net.has_value());
	QCOMPARE(net->scheme(), DirectoryAddress::Scheme::Lan);
	QCOMPARE(net->toString(), QStringLiteral("lan://server/share"));

	QVERIFY(!DirectoryAddress::parse(QStringLiteral("ftp://host/dir")).has_value());
}

void TestDirectoryExplorer::testRelativeAddress() {
#ifdef Q_OS_WIN
	const auto base = DirectoryAddress::parse(QStringLiteral("file:///C:/temp/docs"));
	QVERIFY(base.has_value());

	const auto parent = DirectoryAddress::parse(QStringLiteral("..\\data"), *base);
	QVERIFY(parent.has_value());
	QCOMPARE(parent->toString(), QStringLiteral("file:///C:/temp/data"));

	const auto child = base->child(QStringLiteral("sub"));
	QCOMPARE(child.toString(), QStringLiteral("file:///C:/temp/docs/sub"));
#endif

	const auto lanBase = DirectoryAddress::parse(QStringLiteral("lan://server/share/docs"));
	QVERIFY(lanBase.has_value());
	const auto lanChild = DirectoryAddress::parse(QStringLiteral("sub"), *lanBase);
	QVERIFY(lanChild.has_value());
	QCOMPARE(lanChild->toString(), QStringLiteral("lan://server/share/docs/sub"));

	const auto lanUp = DirectoryAddress::parse(QStringLiteral(".."), *lanBase);
	QVERIFY(lanUp.has_value());
	QCOMPARE(lanUp->toString(), QStringLiteral("lan://server/share"));

	const auto cleaned = DirectoryAddress::parse(QStringLiteral("file:///C:/temp/../target"));
	QVERIFY(cleaned.has_value());
	QCOMPARE(cleaned->toString(), QStringLiteral("file:///C:/target"));
}

void TestDirectoryExplorer::testZipAddress() {
	const auto archive = DirectoryAddress::parse(
		QStringLiteral("zip://C:/archives/data.zip!/docs/sub"));
	QVERIFY(archive.has_value());
	QCOMPARE(archive->scheme(), DirectoryAddress::Scheme::Zip);
	QCOMPARE(archive->archivePath(), QStringLiteral("C:/archives/data.zip"));
	QCOMPARE(archive->innerPath(), QStringLiteral("/docs/sub"));
	QCOMPARE(archive->toString(), QStringLiteral("zip://C:/archives/data.zip!/docs/sub"));

	const auto parent = archive->parent();
	QVERIFY(parent.has_value());
	QCOMPARE(parent->innerPath(), QStringLiteral("/docs"));

	const auto root = parent->parent();
	QVERIFY(root.has_value());
	QVERIFY(root->isArchiveRoot());
	QCOMPARE(root->toString(), QStringLiteral("zip://C:/archives/data.zip!/"));

	const auto escaped = DirectoryAddress::parse(
		QStringLiteral("zip://C:/archives/data.zip!/.."));
	QVERIFY(!escaped.has_value());

	const auto child = archive->child(QStringLiteral("file.txt"));
	QCOMPARE(child.toString(),
		QStringLiteral("zip://C:/archives/data.zip!/docs/sub/file.txt"));
}

void TestDirectoryExplorer::testHttpAddress() {
	const auto address = DirectoryAddress::parse(QStringLiteral("http://example.com/docs/"));
	QVERIFY(address.has_value());
	QCOMPARE(address->scheme(), DirectoryAddress::Scheme::Http);
	QCOMPARE(address->authority(), QStringLiteral("example.com"));
	QCOMPARE(address->path(), QStringLiteral("/docs"));
	QCOMPARE(address->toString(), QStringLiteral("http://example.com/docs"));

	const auto root = address->parent();
	QVERIFY(root.has_value());
	QCOMPARE(root->path(), QStringLiteral("/"));
	QCOMPARE(root->toString(), QStringLiteral("http://example.com/"));

	const auto resolved = DirectoryAddress::parse(QStringLiteral("../file.txt"), *address);
	QVERIFY(resolved.has_value());
	QCOMPARE(resolved->path(), QStringLiteral("/file.txt"));

	// Адрес каталога не заканчивается слэшем, но вложенный путь должен
	// строиться от каталога, а не от «файла» docs.
	const auto child = address->child(QStringLiteral("page.txt"));
	QCOMPARE(child.toString(), QStringLiteral("http://example.com/docs/page.txt"));
	const auto relativeChild = DirectoryAddress::parse(QStringLiteral("page.txt"), *address);
	QVERIFY(relativeChild.has_value());
	QCOMPARE(relativeChild->toString(), QStringLiteral("http://example.com/docs/page.txt"));
}

void TestDirectoryExplorer::testFileSourceOperations() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("source")));
	QVERIFY(root.mkdir(QStringLiteral("target")));
	QVERIFY(root.mkdir(QStringLiteral("source/nested")));

	QFile sourceFile(root.filePath(QStringLiteral("source/nested/data.txt")));
	QVERIFY(sourceFile.open(QIODevice::WriteOnly));
	sourceFile.write("payload");
	sourceFile.close();

	DirectoryExplorerService service;
	QString error;

	const auto sourceAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("source")));
	const auto entries = service.list(sourceAddress, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(entries.size() >= 1);
	QCOMPARE(entries.first().name, QStringLiteral("nested"));
	QVERIFY(entries.first().isDirectory);

	const auto nestedAddress = sourceAddress.child(QStringLiteral("nested"));
	const auto nestedEntries = service.list(nestedAddress, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(nestedEntries.size(), 1);
	QCOMPARE(nestedEntries.first().name, QStringLiteral("data.txt"));
	QCOMPARE(nestedEntries.first().size, qint64(7));

	const auto targetAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("target")));
	QVERIFY(service.copy(sourceAddress, targetAddress, false, error));
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("target/source/nested/data.txt"))));

	const auto copyAddress = targetAddress.child(QStringLiteral("source"));
	const auto created = targetAddress.child(QStringLiteral("created"));
	QVERIFY(service.createDirectory(created, error));
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(QDir(root.filePath(QStringLiteral("target/created"))).exists());

	QVERIFY(service.remove(copyAddress, error));
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(!QDir(root.filePath(QStringLiteral("target/source"))).exists());

	QVERIFY(service.rename(created, QStringLiteral("renamed"), error));
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(QDir(root.filePath(QStringLiteral("target/renamed"))).exists());

	// Копирование элемента в его же каталог — ошибка, а не удаление исходника.
	const auto renamedAddress = targetAddress.child(QStringLiteral("renamed"));
	QVERIFY(!service.copy(renamedAddress, targetAddress, true, error));
	QVERIFY(!error.isEmpty());
	QVERIFY(QDir(root.filePath(QStringLiteral("target/renamed"))).exists());
}

void TestDirectoryExplorer::testZipSource() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	const auto zipPath = temporary.filePath(QStringLiteral("data.zip"));
	QVERIFY(writeStoredZip(zipPath));

	DirectoryExplorerService service;
	QString error;

	const auto root = DirectoryAddress::parse(
		QStringLiteral("zip://%1!/").arg(zipPath));
	QVERIFY(root.has_value());

	const auto entries = service.list(*root, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(entries.size(), 2);

	QStringList names;
	for (const auto& entry : entries) {
		names.append(entry.name);
	}
	QVERIFY(names.contains(QStringLiteral("docs")));
	QVERIFY(names.contains(QStringLiteral("root.txt")));

	const auto docs = root->child(QStringLiteral("docs"));
	const auto docsEntries = service.list(docs, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(docsEntries.size(), 1);
	QCOMPARE(docsEntries.first().name, QStringLiteral("readme.txt"));

	const auto data = service.readFile(docs.child(QStringLiteral("readme.txt")), error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(data, QByteArrayLiteral("hello from zip"));

	QVERIFY(!service.createDirectory(docs.child(QStringLiteral("new")), error));
	QVERIFY(!error.isEmpty());
}

void TestDirectoryExplorer::testDrillDownNavigation() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("alpha")));
	QVERIFY(root.mkdir(QStringLiteral("beta")));
	QFile file(root.filePath(QStringLiteral("beta/note.txt")));
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("note");
	file.close();

	DirectoryExplorerService service;
	DirectoryTreeDataProvider provider(&service);
	DrillDownTree tree;
	tree.setDataProvider(&provider);

	const auto rootAddress = DirectoryAddress::fromLocalPath(temporary.path());
	QVERIFY(tree.navigateTo(rootAddress.toString()));
	QCOMPARE(tree.model()->rowCount(), 2);
	QCOMPARE(tree.currentLevelId().toString(), rootAddress.toString());

	const auto betaAddress = rootAddress.child(QStringLiteral("beta"));
	QVERIFY(tree.navigateTo(betaAddress.toString()));
	QCOMPARE(tree.model()->rowCount(), 1);
	QVERIFY(tree.currentNode());
	QCOMPARE(tree.currentNode()->name(), QStringLiteral("note.txt"));

	QVERIFY(tree.navigateUp());
	QCOMPARE(tree.currentLevelId().toString(), rootAddress.toString());

	QVERIFY(tree.selectNode(betaAddress.toString()));
	QCOMPARE(tree.currentNode()->name(), QStringLiteral("beta"));
}

void TestDirectoryExplorer::testDrillDownKeyboard() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("alpha")));

	DirectoryExplorerService service;
	DirectoryTreeDataProvider provider(&service);
	DrillDownTree tree;
	tree.setDataProvider(&provider);

	const auto rootAddress = DirectoryAddress::fromLocalPath(temporary.path());
	QVERIFY(tree.navigateTo(rootAddress.toString()));

	QSignalSpy switchSpy(&tree, &DrillDownTree::panelSwitchRequested);
	QTest::keyClick(&tree, Qt::Key_Tab);
	QCOMPARE(switchSpy.count(), 1);
	QCOMPARE(switchSpy.first().at(0).toBool(), true);

	QSignalSpy switchBackSpy(&tree, &DrillDownTree::panelSwitchRequested);
	QTest::keyClick(&tree, Qt::Key_Backtab);
	QCOMPARE(switchBackSpy.count(), 1);
	QCOMPARE(switchBackSpy.first().at(0).toBool(), false);

	QVERIFY(tree.selectNode(rootAddress.child(QStringLiteral("alpha")).toString()));
	tree.activateCurrent();
	QCOMPARE(tree.currentLevelId().toString(),
		rootAddress.child(QStringLiteral("alpha")).toString());

	QTest::keyClick(&tree, Qt::Key_Backspace);
	QCOMPARE(tree.currentLevelId().toString(), rootAddress.toString());
}

void TestDirectoryExplorer::testDrillDownSorting() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("alpha")));
	QVERIFY(root.mkdir(QStringLiteral("beta")));

	QFile largeFile(root.filePath(QStringLiteral("z.txt")));
	QVERIFY(largeFile.open(QIODevice::WriteOnly));
	largeFile.write("12345");
	largeFile.close();

	QFile smallFile(root.filePath(QStringLiteral("a.txt")));
	QVERIFY(smallFile.open(QIODevice::WriteOnly));
	smallFile.write("1");
	smallFile.close();

	DirectoryExplorerService service;
	DirectoryTreeDataProvider provider(&service);
	DrillDownTree tree;
	tree.setDataProvider(&provider);

	const auto rootAddress = DirectoryAddress::fromLocalPath(temporary.path());
	QVERIFY(tree.navigateTo(rootAddress.toString()));

	auto* model = dynamic_cast<DrillDownTreeModel*>(tree.model());
	QVERIFY(model);
	QCOMPARE(model->rowCount(), 4);

	tree.sortByColumn(0, Qt::DescendingOrder);
	QCOMPARE(tree.sortColumn(), 0);
	QVERIFY(model->nodeAt(0)->properties().value(QStringLiteral("isDir")).toBool());
	QVERIFY(model->nodeAt(1)->properties().value(QStringLiteral("isDir")).toBool());
	QCOMPARE(model->nodeAt(0)->name(), QStringLiteral("beta"));
	QCOMPARE(model->nodeAt(1)->name(), QStringLiteral("alpha"));
	QVERIFY(!model->nodeAt(2)->properties().value(QStringLiteral("isDir")).toBool());

	// Размер: каталоги (0) выше, затем a.txt, затем z.txt.
	const int sizeColumn = tree.columnIndex(QStringLiteral("size"));
	QCOMPARE(sizeColumn, 2);
	tree.sortByColumn(sizeColumn, Qt::AscendingOrder);
	QVERIFY(model->nodeAt(0)->properties().value(QStringLiteral("isDir")).toBool());
	QVERIFY(model->nodeAt(1)->properties().value(QStringLiteral("isDir")).toBool());
	QCOMPARE(model->nodeAt(2)->name(), QStringLiteral("a.txt"));
	QCOMPARE(model->nodeAt(3)->name(), QStringLiteral("z.txt"));

	// Щелчок по заголовку переключает направление той же колонки.
	QMetaObject::invokeMethod(&tree, "onHeaderClicked", Qt::DirectConnection,
		Q_ARG(int, sizeColumn));
	QCOMPARE(tree.sortColumn(), sizeColumn);
	QCOMPARE(tree.sortOrder(), Qt::DescendingOrder);
	QCOMPARE(model->nodeAt(0)->properties().value(QStringLiteral("isDir")).toBool(), true);
	QCOMPARE(model->nodeAt(2)->name(), QStringLiteral("z.txt"));
}

void TestDirectoryExplorer::testDrillDownIndexColumn() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("alpha")));
	QVERIFY(root.mkdir(QStringLiteral("beta")));
	QFile a(root.filePath(QStringLiteral("a.txt")));
	QVERIFY(a.open(QIODevice::WriteOnly));
	a.write("a");
	a.close();
	QFile z(root.filePath(QStringLiteral("z.txt")));
	QVERIFY(z.open(QIODevice::WriteOnly));
	z.write("zz");
	z.close();

	DirectoryExplorerService service;
	DirectoryTreeDataProvider provider(&service);
	DrillDownTree tree;
	tree.setDataProvider(&provider);
	tree.resize(800, 400);
	tree.show();
	QVERIFY(tree.navigateTo(
		DirectoryAddress::fromLocalPath(temporary.path()).toString()));

	auto* model = dynamic_cast<DrillDownTreeModel*>(tree.model());
	QVERIFY(model);
	const int indexColumn = tree.columnIndex(QStringLiteral("index"));
	QVERIFY(indexColumn >= 0);
	QCOMPARE(tree.header()->sectionResizeMode(0), QHeaderView::Interactive);
	QCOMPARE(tree.header()->sectionSize(indexColumn), 48);

	// Пользовательский размер колонки переживает перезаполнение уровня.
	tree.header()->resizeSection(0, 333);
	QCOMPARE(tree.header()->sectionSize(0), 333);
	const auto alphaAddress = DirectoryAddress::fromLocalPath(temporary.path())
		.child(QStringLiteral("alpha"));
	QVERIFY(tree.navigateTo(alphaAddress.toString()));
	QCOMPARE(tree.header()->sectionSize(0), 333);
	QVERIFY(tree.navigateUp());
	QCOMPARE(tree.header()->sectionSize(0), 333);
	QVERIFY(tree.refresh());
	QCOMPARE(tree.header()->sectionSize(0), 333);
	tree.sortByColumn(0, Qt::AscendingOrder);
	QCOMPARE(tree.header()->sectionSize(0), 333);

	QCOMPARE(model->item(0, indexColumn)->text(), QStringLiteral("1"));
	QCOMPARE(model->item(1, indexColumn)->text(), QStringLiteral("2"));
	QCOMPARE(model->item(3, indexColumn)->text(), QStringLiteral("4"));

	tree.sortByColumn(0, Qt::AscendingOrder);
	for (int row = 0; row < model->rowCount(); row++) {
		QCOMPARE(model->item(row, indexColumn)->text(),
			QString::number(row + 1));
	}
}

void TestDirectoryExplorer::testDrillDownContextMenu() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("alpha")));

	DirectoryExplorerService service;
	DirectoryTreeDataProvider provider(&service);
	DrillDownTree tree;
	tree.setDataProvider(&provider);
	tree.resize(640, 400);
	tree.show();
	QTest::qWait(50);

	const auto rootAddress = DirectoryAddress::fromLocalPath(temporary.path());
	QVERIFY(tree.navigateTo(rootAddress.toString()));
	tree.selectNode(rootAddress.child(QStringLiteral("alpha")).toString());

	const auto index = tree.currentIndex();
	QVERIFY(index.isValid());

	QSignalSpy menuSpy(&tree, &DrillDownTree::nodeContextMenuRequested);
	const auto center = tree.visualRect(index).center();
	QContextMenuEvent contextEvent(QContextMenuEvent::Mouse, center,
		tree.viewport()->mapToGlobal(center));
	QApplication::sendEvent(tree.viewport(), &contextEvent);
	QTRY_COMPARE(menuSpy.count(), 1);

	menuSpy.clear();
	QTest::mouseDClick(tree.viewport(), Qt::RightButton, Qt::NoModifier,
		tree.visualRect(index).center());
	QTRY_COMPARE(menuSpy.count(), 1);
	QCOMPARE(tree.currentLevelId().toString(), rootAddress.toString());

	auto node = menuSpy.first().at(0).value<TreeNodePtr>();
	QVERIFY(node);
	QCOMPARE(node->name(), QStringLiteral("alpha"));
}

void TestDirectoryExplorer::testEmptyAreaContextMenu() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	DirectoryExplorerService service;
	DualExplorerPanel panel(&service);
	panel.resize(500, 300);
	panel.show();
	QVERIFY(panel.navigateTo(
		DirectoryAddress::fromLocalPath(temporary.path()).toString()));
	QTest::qWait(30);

	auto* tree = panel.tree();
	QSignalSpy spy(tree, &DrillDownTree::emptyAreaContextMenuRequested);
	auto* viewport = tree->viewport();
	const QPoint position(5, viewport->height() - 5);
	QVERIFY(QMetaObject::invokeMethod(viewport, "customContextMenuRequested",
		Qt::DirectConnection, Q_ARG(QPoint, position)));
	QTRY_COMPARE(spy.count(), 1);
}

void TestDirectoryExplorer::testBreadCrumbsAndPanel() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("left")));
	QVERIFY(root.mkdir(QStringLiteral("right")));

	DirectoryExplorerService service;
	DualExplorerPanel panel(&service);

	const auto leftAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("left")));
	const auto rightAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("right")));

	QVERIFY(panel.navigateTo(leftAddress.toString()));
	QCOMPARE(panel.currentAddress().toString(), leftAddress.toString());
	QCOMPARE(panel.breadCrumbs()->address().toString(), leftAddress.toString());
	QCOMPARE(panel.tree()->model()->rowCount(), 0);

	panel.breadCrumbs()->startEditing();
	QVERIFY(panel.breadCrumbs()->isEditing());
	panel.breadCrumbs()->lineEdit()->setText(rightAddress.toString());
	QTest::keyClick(panel.breadCrumbs()->lineEdit(), Qt::Key_Return);
	QCOMPARE(panel.currentAddress().toString(), rightAddress.toString());
	QVERIFY(!panel.breadCrumbs()->isEditing());

	QVERIFY(panel.goUp());
	QCOMPARE(panel.currentAddress().toString(),
		DirectoryAddress::fromLocalPath(temporary.path()).toString());
}

void TestDirectoryExplorer::testBreadCrumbsDrives() {
#ifdef Q_OS_WIN
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	DirectoryExplorerService service;
	BreadCrumbsTree crumbs(&service);
	const auto address = DirectoryAddress::fromLocalPath(temporary.path());
	crumbs.setAddress(address);
	QCoreApplication::processEvents();

	QToolButton* computer = nullptr;
	for (auto* button : crumbs.findChildren<QToolButton*>()) {
		if (button->accessibleName() == QStringLiteral("Компьютер")) {
			computer = button;
			break;
		}
	}

	QVERIFY(computer);
	QCOMPARE(computer->popupMode(), QToolButton::InstantPopup);
	QVERIFY(computer->menu());

	const bool invoked = QMetaObject::invokeMethod(computer->menu(), "aboutToShow",
		Qt::DirectConnection);
	QVERIFY(invoked);
	QVERIFY(computer->menu()->actions().size() >= 2);

	bool hasDrive = false;
	for (auto* action : computer->menu()->actions()) {
		if (action->text().contains(QStringLiteral("💽"))) {
			hasDrive = true;
			break;
		}
	}
	QVERIFY(hasDrive);

	std::optional<DirectoryAddress> chosen;
	QObject::connect(&crumbs, &BreadCrumbsTree::addressActivated, &crumbs,
		[&chosen](const DirectoryAddress& activated) {
			chosen = activated;
		});

	for (auto* action : computer->menu()->actions()) {
		if (action->text().contains(QStringLiteral("💽"))) {
			action->trigger();
			break;
		}
	}
	QVERIFY(chosen.has_value());
	QCOMPARE(chosen->scheme(), DirectoryAddress::Scheme::File);
	QVERIFY(chosen->nativePath().contains(QLatin1Char(':')));
#else
	QSKIP("Список дисков — особенность Windows");
#endif
}

void TestDirectoryExplorer::testBreadCrumbsRemembersDrivePath() {
#ifdef Q_OS_WIN
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	const auto saved = DirectoryAddress::fromLocalPath(temporary.path());
	QVERIFY(saved.isValid());

	const QString savedDrive = saved.nativePath().left(2).toUpper();
	QString otherDrive;
	for (const auto& drive : QDir::drives()) {
		const QString letter = drive.absolutePath().left(2).toUpper();
		if (letter != savedDrive) {
			otherDrive = drive.absolutePath();
			break;
		}
	}

	if (otherDrive.isEmpty()) {
		QSKIP("Нужен второй диск для проверки памяти путей");
	}

	DirectoryExplorerService service;
	DualExplorerPanel panel(&service);
	QVERIFY(panel.navigateTo(saved.toString()));

	// Уходим на другой диск; путь на первом диске должен запомниться.
	const auto otherAddress = DirectoryAddress::fromLocalPath(otherDrive);
	QVERIFY(panel.navigateTo(otherAddress.toString()));
	QCoreApplication::processEvents();

	BreadCrumbsTree* crumbs = panel.breadCrumbs();
	QVERIFY(crumbs);
	QToolButton* computer = nullptr;
	for (auto* button : crumbs->findChildren<QToolButton*>()) {
		if (button->accessibleName() == QStringLiteral("Компьютер")) {
			computer = button;
			break;
		}
	}

	QVERIFY(computer);
	QVERIFY(computer->menu());
	QMetaObject::invokeMethod(computer->menu(), "aboutToShow",
		Qt::DirectConnection);

	QAction* savedDriveAction = nullptr;
	for (auto* action : computer->menu()->actions()) {
		if (action->text().startsWith(
			QStringLiteral("💽 %1").arg(savedDrive))) {
			savedDriveAction = action;
			break;
		}
	}

	QVERIFY(savedDriveAction);
	savedDriveAction->trigger();
	QCOMPARE(panel.currentAddress().nativePath(), saved.nativePath());
#else
	QSKIP("Память путей по дискам — особенность Windows");
#endif
}

void TestDirectoryExplorer::testBreadCrumbsCollapseOnResize() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QString deep = temporary.path();
	for (int level = 0; level < 5; level++) {
		deep += QStringLiteral("/level-%1").arg(level);
	}
	QVERIFY(QDir().mkpath(deep));

	DirectoryExplorerService service;
	BreadCrumbsTree crumbs(&service);
	crumbs.resize(1200, 30);
	crumbs.show();
	QTest::qWait(30);
	crumbs.setAddress(DirectoryAddress::fromLocalPath(deep));
	QCoreApplication::processEvents();

	auto* computer = crumbs.findChild<QToolButton*>(
		QStringLiteral("BreadCrumbSegment"));
	QVERIFY(computer);
	QCOMPARE(computer->text(), QStringLiteral("💻"));
	QCOMPARE(computer->accessibleName(), QStringLiteral("Компьютер"));

	auto* ellipsis = crumbs.findChild<QToolButton*>(
		QStringLiteral("BreadCrumbEllipsis"));
	QVERIFY(ellipsis);

	// В широкой панели путь виден целиком.
	QVERIFY(ellipsis->isHidden());

	crumbs.resize(240, 30);
	QCoreApplication::processEvents();
	QVERIFY(!ellipsis->isHidden());
	QVERIFY(!computer->isHidden());
	QVERIFY(crumbs.minimumSizeHint().width() <= crumbs.width());

	// Текущий каталог остаётся видимым при схлопывании начала пути.
	auto* current = crumbs.findChild<QLabel*>(QStringLiteral("BreadCrumbCurrent"));
	QVERIFY(current);
	QVERIFY(!current->isHidden());
	QVERIFY(current->width() > 0);
	QVERIFY(current->text().contains(QStringLiteral("level")));
	QCOMPARE(current->toolTip(), DirectoryAddress::fromLocalPath(deep).toString());
}

void TestDirectoryExplorer::testExplorerHistory() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("a")));
	QVERIFY(root.mkdir(QStringLiteral("b")));
	QVERIFY(root.mkdir(QStringLiteral("c")));

	const auto rootAddress = DirectoryAddress::fromLocalPath(temporary.path());
	const auto a = rootAddress.child(QStringLiteral("a"));
	const auto b = rootAddress.child(QStringLiteral("b"));
	const auto c = rootAddress.child(QStringLiteral("c"));

	DirectoryExplorerService service;
	DualExplorerPanel panel(&service);
	panel.resize(500, 300);
	panel.show();
	QVERIFY(panel.navigateTo(rootAddress));
	panel.tree()->header()->resizeSection(0, 321);
	QCOMPARE(panel.tree()->header()->sectionSize(0), 321);
	QVERIFY(panel.navigateTo(a));
	QCOMPARE(panel.tree()->header()->sectionSize(0), 321);
	QVERIFY(panel.navigateTo(b));
	QCOMPARE(panel.tree()->header()->sectionSize(0), 321);
	QVERIFY(panel.canGoBack());
	QVERIFY(!panel.canGoForward());

	QVERIFY(panel.goBack());
	QCOMPARE(panel.currentAddress(), a);
	QVERIFY(panel.canGoForward());
	QVERIFY(panel.goForward());
	QCOMPARE(panel.currentAddress(), b);

	QVERIFY(panel.goBack());
	QVERIFY(panel.navigateTo(c));
	QVERIFY(!panel.canGoForward());

	panel.setHistoryDepth(2);
	QVERIFY(panel.canGoBack());
	QVERIFY(panel.goBack());
	QCOMPARE(panel.currentAddress(), a);
	QVERIFY(!panel.canGoBack());
}

void TestDirectoryExplorer::testDualExplorerDocument() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);

	QCOMPARE(document.activePanelIndex(), 0);
	QVERIFY(document.leftPanel() != nullptr);
	QVERIFY(document.rightPanel() != nullptr);

	const auto one = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("two")));

	QVERIFY(document.navigate(0, one.toString()));
	QVERIFY(document.navigate(1, two.toString()));
	QCOMPARE(document.leftPanel()->currentAddress().toString(), one.toString());
	QCOMPARE(document.rightPanel()->currentAddress().toString(), two.toString());

	RibbonButton* backButton = nullptr;
	RibbonButton* forwardButton = nullptr;
	for (auto* button : document.findChildren<RibbonButton*>()) {
		if (button->toolTip().contains(QStringLiteral("Назад"))) {
			backButton = button;
		}
		else if (button->toolTip().contains(QStringLiteral("Вперёд"))) {
			forwardButton = button;
		}
	}
	QVERIFY(backButton);
	QVERIFY(forwardButton);
	QVERIFY(backButton->isEnabled());
	QVERIFY(!forwardButton->isEnabled());

	document.setActivePanel(1, false);
	QCOMPARE(document.activePanelIndex(), 1);
	QVERIFY(document.rightPanel()->isActive());
	QVERIFY(!document.leftPanel()->isActive());

	document.setActivePanel(0, false);
	QVERIFY(document.leftPanel()->isActive());
}

void TestDirectoryExplorer::testExplorerColumnsSettings() {
	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 500);
	document.show();
	QTest::qWait(30);

	const auto groups = document.createPropertyGroups(&document);
	QCOMPARE(groups.size(), 2);
	auto* editor = qobject_cast<ExplorerColumnsEditor*>(groups.at(1).editor);
	QVERIFY(editor);
	auto* list = editor->findChild<QListWidget*>(
		QStringLiteral("ExplorerColumnsList"));
	QVERIFY(list);

	QListWidgetItem* nameItem = nullptr;
	QListWidgetItem* indexItem = nullptr;
	QListWidgetItem* sizeItem = nullptr;
	for (int row = 0; row < list->count(); row++) {
		auto* item = list->item(row);
		const auto alias = item->data(Qt::UserRole).toString();
		if (alias == QLatin1String("name")) {
			nameItem = item;
		}
		else if (alias == QLatin1String("index")) {
			indexItem = item;
		}
		else if (alias == QLatin1String("size")) {
			sizeItem = item;
		}
	}
	QVERIFY(nameItem);
	QVERIFY(indexItem);
	QVERIFY(sizeItem);
	QVERIFY(!(nameItem->flags() & Qt::ItemIsUserCheckable));

	// Скрываем «Размер»: колонка исчезает у обеих панелей.
	sizeItem->setCheckState(Qt::Unchecked);
	QCoreApplication::processEvents();
	QCOMPARE(document.leftPanel()->tree()->columnIndex(QStringLiteral("size")), -1);
	QCOMPARE(document.rightPanel()->tree()->columnIndex(QStringLiteral("size")), -1);

	// Поднимаем «#» выше «Имени»: порядок колонок общий для панелей.
	list->setCurrentItem(indexItem);
	auto* up = editor->findChild<QToolButton*>(
		QStringLiteral("ExplorerColumnsUp"));
	QVERIFY(up);
	up->click();
	QCoreApplication::processEvents();
	const auto firstColumns = document.leftPanel()->tree()->columns();
	QVERIFY(!firstColumns.isEmpty());
	QCOMPARE(firstColumns.first().alias, QStringLiteral("index"));
	QCOMPARE(document.rightPanel()->tree()->columns().first().alias,
		QStringLiteral("index"));
}

void TestDirectoryExplorer::testSingleExplorerDocument() {
	DirectoryExplorerService service;
	SingleExplorerDocument document(&service);
	document.resize(700, 500);
	document.show();
	QTest::qWait(30);

	QCOMPARE(document.panelCount(), 1);
	QVERIFY(document.mainPanel());
	QVERIFY(!document.rightPanel());
	QCOMPARE(document.mainPanel()->alias(), QStringLiteral("main"));
	QVERIFY(document.mainPanel()->breadCrumbs());

	const auto groups = document.createPropertyGroups(&document);
	QCOMPARE(groups.size(), 2);
	QCOMPARE(groups.at(0).id, QStringLiteral("view"));
	QCOMPARE(groups.at(1).id, QStringLiteral("columns"));
	QVERIFY(qobject_cast<ExplorerColumnsEditor*>(groups.at(1).editor));
}

void TestDirectoryExplorer::testDocumentTabSwitching() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("left")));
	QVERIFY(root.mkdir(QStringLiteral("right")));

	for (const auto& directory : { QStringLiteral("left"), QStringLiteral("right") }) {
		QFile file(root.filePath(directory + QStringLiteral("/item.txt")));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("item");
		file.close();
	}

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	const auto left = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("left")));
	const auto right = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("right")));
	QVERIFY(document.navigate(0, left.toString()));
	QVERIFY(document.navigate(1, right.toString()));

	document.setActivePanel(0, false);
	QCOMPARE(document.activePanelIndex(), 0);
	QCOMPARE(document.leftPanel()->tree()->selectedNodes().size(), 1);
	QCOMPARE(document.rightPanel()->tree()->selectedNodes().size(), 0);

	// Tab из дерева активной панели переключает панель и переносит фокус.
	document.leftPanel()->tree()->setFocus(Qt::OtherFocusReason);
	QTest::keyClick(document.leftPanel()->tree(), Qt::Key_Tab);
	QCOMPARE(document.activePanelIndex(), 1);
	QCOMPARE(document.leftPanel()->tree()->selectedNodes().size(), 0);
	QCOMPARE(document.rightPanel()->tree()->selectedNodes().size(), 1);
	QVERIFY(document.rightPanel()->tree()->hasFocus());

	QTest::keyClick(document.rightPanel()->tree(), Qt::Key_Backtab);
	QCOMPARE(document.activePanelIndex(), 0);
	QCOMPARE(document.leftPanel()->tree()->selectedNodes().size(), 1);
	QCOMPARE(document.rightPanel()->tree()->selectedNodes().size(), 0);

	const auto groups = document.createPropertyGroups(&document);
	QCOMPARE(groups.size(), 2);
	QCOMPARE(groups.at(0).id, QStringLiteral("view"));
	auto* properties = qobject_cast<PropertiesListWidget*>(groups.at(0).editor);
	QVERIFY(properties);
	QVERIFY(properties->propertyIds().contains(QStringLiteral("showHidden")));
	QVERIFY(properties->propertyIds().contains(QStringLiteral("history.depth")));
	QCOMPARE(groups.at(1).id, QStringLiteral("columns"));
	auto* columnsEditor = qobject_cast<ExplorerColumnsEditor*>(groups.at(1).editor);
	QVERIFY(columnsEditor);
	QVERIFY(!columnsEditor->columns().isEmpty());
}

void TestDirectoryExplorer::testNodeContextMenuClipboard() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("source")));
	QVERIFY(root.mkdir(QStringLiteral("target")));

	const QString sourcePath = root.filePath(QStringLiteral("source/file.txt"));
	QFile sourceFile(sourcePath);
	QVERIFY(sourceFile.open(QIODevice::WriteOnly));
	sourceFile.write("payload");
	sourceFile.close();

	const QString markerPath = root.filePath(QStringLiteral("target/marker.txt"));
	QFile markerFile(markerPath);
	QVERIFY(markerFile.open(QIODevice::WriteOnly));
	markerFile.write("marker");
	markerFile.close();

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(100);

	auto* tree = document.leftPanel()->tree();
	const auto sourceAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("source")));
	const auto targetAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("target")));
	QVERIFY(document.navigate(0, sourceAddress.toString()));
	tree->selectNode(sourceAddress.child(QStringLiteral("file.txt")).toString());

	QStringList menuActions;
	const auto triggerAction = [&](const QString& text) {
		bool found = false;
		QTimer::singleShot(0, [&, text] {
			auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
			if (!menu) {
				return;
			}

			for (auto* action : menu->actions()) {
				if (!action->isSeparator()) {
					menuActions.append(action->text());
				}
			}
			for (auto* action : menu->actions()) {
				if (action->text() == text) {
					found = true;
					action->trigger();
					break;
				}
			}
			menu->close();
		});
		// Страховка от зависания, если меню не появилось.
		QTimer::singleShot(2000, [] {
			if (auto* popup = QApplication::activePopupWidget()) {
				popup->close();
			}
		});

		const auto index = tree->currentIndex();
		if (!index.isValid()) {
			return false;
		}
		QTest::mouseDClick(tree->viewport(), Qt::RightButton, Qt::NoModifier,
			tree->visualRect(index).center());
		return found;
	};

	QVERIFY(triggerAction(QStringLiteral("Копировать путь")));
	QVERIFY(menuActions.contains(QStringLiteral("Редактировать (F4)")));
	QVERIFY(!menuActions.contains(QStringLiteral("Просмотр (F3)")));
	QVERIFY(menuActions.contains(QStringLiteral("Копировать в другую панель (Shift+F5)")));
	QVERIFY(menuActions.contains(QStringLiteral("Переименовать (F2)")));
	QVERIFY(menuActions.contains(QStringLiteral("Удалить (F8)")));
	QVERIFY2(menuActions.contains(QStringLiteral("Копировать имя файла")),
		qPrintable(menuActions.join(QStringLiteral(" | "))));
	QVERIFY(menuActions.contains(QStringLiteral("Свойства")));

	auto* clipboard = QGuiApplication::clipboard();
	QVERIFY(clipboard);
	QVERIFY(clipboard->text().contains(QStringLiteral("file.txt")));

	QVERIFY(triggerAction(QStringLiteral("Копировать в буфер обмена (F5)")));
	QVERIFY(clipboard->mimeData());
	QVERIFY(clipboard->mimeData()->hasUrls());

	QVERIFY(document.navigate(0, targetAddress.toString()));
	tree->selectNode(targetAddress.child(QStringLiteral("marker.txt")).toString());
	QVERIFY(triggerAction(QStringLiteral("Вставить из буфера обмена")));
	QVERIFY(QFileInfo(root.filePath(QStringLiteral("target/file.txt"))).exists());
}

void TestDirectoryExplorer::testRibbonOverflow() {
	DocumentRibbon ribbon;
	ribbon.resize(400, 60);
	ribbon.show();
	QTest::qWait(50);

	auto* firstGroup = ribbon.addGroup(QStringLiteral("Файлы"));
	auto* secondGroup = ribbon.addGroup(QStringLiteral("Правка"));
	QVERIFY(firstGroup);
	QVERIFY(secondGroup);

	for (int index = 0; index < 6; index++) {
		auto* button = ribbon.addButton(firstGroup, QStringLiteral("📄"),
			QStringLiteral("Действие %1").arg(index));
		QVERIFY(button);
	}
	for (int index = 0; index < 6; index++) {
		auto* button = ribbon.addButton(secondGroup, QStringLiteral("✎"),
			QStringLiteral("Правка %1").arg(index));
		QVERIFY(button);
	}

	auto* overflow = ribbon.findChild<QToolButton*>(QStringLiteral("RibbonOverflow"));
	QVERIFY(overflow);

	ribbon.resize(160, 60);
	QCoreApplication::processEvents();
	QVERIFY(!overflow->isHidden());
	int hidden = 0;
	for (auto* button : ribbon.findChildren<RibbonButton*>()) {
		if (button->isHidden()) {
			hidden++;
		}
	}
	QVERIFY(hidden > 0);

	ribbon.resize(1200, 60);
	QCoreApplication::processEvents();
	QVERIFY(overflow->isHidden());
	for (auto* button : ribbon.findChildren<RibbonButton*>()) {
		QVERIFY(!button->isHidden());
	}
}

QTEST_MAIN(TestDirectoryExplorer)
#include "test_directory_explorer.moc"

void TestDirectoryExplorer::testExplorerDocumentContextVariables() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));

	const auto one = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("two")));
	QVERIFY(context->setVariable(QStringLiteral("location.left"), one.toString()));
	context->setVariable(QStringLiteral("location.right"), two.toString());
	document.setContext(context);

	// Стандартные имена: location — активная панель, у панелей свои адреса.
	QCOMPARE(context->variable(QStringLiteral("location")).toString(), one.toString());
	QCOMPARE(context->variable(QStringLiteral("location.left")).toString(),
		one.toString());
	QCOMPARE(context->variable(QStringLiteral("location.right")).toString(),
		two.toString());
	QCOMPARE(context->variable(QStringLiteral("panel.active")).toString(),
		QStringLiteral("left"));
	// `path` — второе имя location: значение одно, имён два, и оба видны в
	// перечислении переменных документа.
	QVERIFY(context->variableNames().contains(QStringLiteral("path")));
	QVERIFY(context->variableNames().contains(QStringLiteral("location")));
	QCOMPARE(context->variable(QStringLiteral("path")).toString(), one.toString());
	// Имя вкладки — последний каталог пути.
	QCOMPARE(document.title(), QStringLiteral("one"));
	QCOMPARE(document.tabToolTip(), one.toString());

	// Активная панель переезжает — location и title следуют за ней.
	document.setActivePanel(1, false);
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		two.toString());
	QCOMPARE(context->variable(QStringLiteral("panel.active")).toString(),
		QStringLiteral("right"));
	QCOMPARE(document.title(), QStringLiteral("two"));

	// Запись по алиасу навигирует активную панель и обновляет location.
	context->setVariable(QStringLiteral("path"), one.toString());
	QCOMPARE(document.rightPanel()->currentAddress().toString(), one.toString());
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		one.toString());
}
