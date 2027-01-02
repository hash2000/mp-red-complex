#include <QtTest/QtTest>

#include "Content/DirectoryExplorerModule/data_providers/directory_tree_data_provider.h"
#include "Content/DirectoryExplorerModule/documents/dual_explorer_document.h"
#include "Content/DirectoryExplorerModule/documents/dual_explorer_document/transfer_dialog.h"
#include "Content/DirectoryExplorerModule/documents/single_explorer_document.h"
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/models/directory_search.h"
#include "Content/DirectoryExplorerModule/models/directory_search_address.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Libs/Base/background_task_registry.h"
#include "Content/DirectoryExplorerModule/services/directory_operation.h"
#include "Content/DirectoryExplorerModule/services/directory_search_operation.h"
#include "Content/DirectoryExplorerModule/services/directory_search_service.h"
#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Content/DirectoryExplorerModule/widgets/dual_explorer_panel.h"
#include "Libs/BaseWidgets/editor/widgets/search_bar.h"
#include "Libs/BaseWidgets/widgets/background_tasks_panel.h"
#include "Content/DirectoryExplorerModule/widgets/explorer_columns_editor.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDataStream>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QSignalSpy>
#include <QShortcut>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#include <zlib.h>

#include <algorithm>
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

/// Кнопка ленты документа по фрагменту подсказки; nullptr — не найдена.
RibbonButton* findRibbonButton(QWidget* document, const QString& tooltipPart) {
	for (auto* button : document->findChildren<RibbonButton*>()) {
		if (button->toolTip().contains(tooltipPart)) {
			return button;
		}
	}

	return nullptr;
}

/// Открыть контекстное меню узла и выполнить пункт `text`. `actions` —
/// собранные подписи пунктов (для проверки состава меню). Возвращает true,
/// если пункт найден и вызван.
bool triggerNodeMenuAction(DrillDownTree* tree, const QString& text,
	QStringList* actions = nullptr) {
	bool found = false;
	QTimer::singleShot(0, [&found, text, actions] {
		auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
		if (!menu) {
			return;
		}

		for (auto* action : menu->actions()) {
			if (action->isSeparator()) {
				continue;
			}

			if (actions) {
				actions->append(action->text());
			}
			if (!found && action->text() == text) {
				found = true;
				action->trigger();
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
}

/// Контроллер для перехвата вывода в консоль: операции проводника
/// сообщают итог и полные адреса через CommandController::printSuccess.
class ConsoleCaptureController final : public CommandController {
public:
	ConsoleCaptureController()
		: CommandController(nullptr) {
	}

	~ConsoleCaptureController() override = default;

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return nullptr;
	}

private:
	void initContext() override {
	}
};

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
	void testDrillDownModelBatchesRebuild();
	void testDrillDownContextMenu();
	void testEmptyAreaContextMenu();
	void testBreadCrumbsAndPanel();
	void testBreadCrumbsDrives();
	void testBreadCrumbsRemembersDrivePath();
	void testBreadCrumbsCollapseOnResize();
	void testBreadCrumbsElidesLongNamesFirst();
	void testExplorerHistory();
	void testDualExplorerDocument();
	void testExplorerRibbonPanelsGroup();
	void testExplorerPanelAddressActions();
	void testExplorerTitleFromDirectory();
	void testExplorerTitleUpdatesOnNavigation();
	void testExplorerTitleNotPinnedByTypeTitle();
	void testExplorerCopySelectionConfirmed();
	void testExplorerFunctionKeyBindings();
	void testExplorerMoveSelectionConfirmed();
	void testExplorerSelectionConfirmation();
	void testExplorerCopyReportsFullPaths();
	void testExplorerCutPaste();
	void testExplorerDocumentContextVariables();
	void testExplorerColumnsSettings();
	void testSingleExplorerDocument();
	void testDocumentTabSwitching();
	void testSearchQuery();
	void testExplorerSearchPanel();
	void testExplorerSearchBar();
	void testExplorerHighlightIncludesDirectories();
	void testSearchOperationMatchesDirectories();
	void testRibbonSearchProperties();
	void testSearchAndHighlightSeparate();
	void testSearchFillsPanelNonRecursive();
	void testSearchFilesAndDirectoriesFilters();
	void testSearchAddressParse();
	void testDirectoryOperation();
	void testAddressEditingScheme();
	void testBreadcrumbChildrenPicker();
	void testBackgroundTasksPanel();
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

void TestDirectoryExplorer::testDrillDownModelBatchesRebuild() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("alpha")));
	QVERIFY(root.mkdir(QStringLiteral("beta")));
	QFile a(root.filePath(QStringLiteral("a.txt")));
	QVERIFY(a.open(QIODevice::WriteOnly));
	a.write("a");
	a.close();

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
	QVERIFY(model->rowCount() >= 3);

	// Перестройка уровня — один reset и ни одного сигнала на строку: строки
	// собираются до прикрепления к модели, оформление ставится тем же проходом.
	QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
	QSignalSpy insertSpy(model, &QAbstractItemModel::rowsInserted);
	QSignalSpy changeSpy(model, &QAbstractItemModel::dataChanged);
	QVERIFY(tree.refresh());
	QCOMPARE(resetSpy.count(), 1);
	QCOMPARE(insertSpy.count(), 0);
	QCOMPARE(changeSpy.count(), 0);

	// Узел берётся по номеру строки без обхода модели, поиск id — по хэшу.
	const auto alpha = DirectoryAddress::fromLocalPath(temporary.path())
		.child(QStringLiteral("alpha")).toString();
	const int alphaRow = model->rowForNodeId(alpha);
	QVERIFY(alphaRow >= 0);
	QVERIFY(model->nodeAt(alphaRow));
	QCOMPARE(model->nodeAt(alphaRow)->id().toString(), alpha);
	QCOMPARE(model->rowForNodeId(QStringLiteral("нет такого узла")), -1);
	QVERIFY(model->nodeAt(-1) == nullptr);
	QVERIFY(model->nodeAt(model->rowCount()) == nullptr);
	QVERIFY(!model->item(alphaRow, 0)->icon().isNull());

	// Подсветка приходит из состояния модели прямо в собранные ячейки.
	tree.setHighlightedIds({ alpha });
	QSignalSpy highlightSpy(model, &QAbstractItemModel::dataChanged);
	QVERIFY(tree.refresh());
	QCOMPARE(highlightSpy.count(), 0);
	const int highlightedRow = model->rowForNodeId(alpha);
	QVERIFY(highlightedRow >= 0);
	const auto background = model->item(highlightedRow, 0)
		->data(Qt::BackgroundRole).value<QBrush>();
	QVERIFY(background.style() != Qt::NoBrush);
	QVERIFY(model->item(highlightedRow, 0)->font().bold());

	// Снятие подсветки перекрашивает уже построенные строки одним сигналом.
	QSignalSpy clearSpy(model, &QAbstractItemModel::dataChanged);
	tree.setHighlightedIds({});
	QCOMPARE(clearSpy.count(), 1);
	QVERIFY(!model->item(highlightedRow, 0)->font().bold());
	QCOMPARE(model->item(highlightedRow, 0)->data(Qt::BackgroundRole),
		QVariant());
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
	// Повторный resize после установки адреса гарантирует пересчёт видимых
	// сегментов: без изменения размера resizeEvent не приходит.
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

void TestDirectoryExplorer::testBreadCrumbsElidesLongNamesFirst() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	// Короткие имена не должны сокращаться никогда: только «...» или целый
	// сегмент. Одно длинное имя — кандидат на сокращение.
	QString deep = temporary.path();
	for (int level = 0; level < 4; level++) {
		deep += QStringLiteral("/d%1").arg(level);
	}
	// Одно длинное имя в середине пути — то, что сокращается первым; текущий
	// каталог короткий и служит маяком.
	deep += QStringLiteral("/very-long-directory-name-for-elision/sub");
	QVERIFY(QDir().mkpath(deep));

	DirectoryExplorerService service;
	BreadCrumbsTree crumbs(&service);
	crumbs.resize(1400, 30);
	crumbs.show();
	QTest::qWait(30);
	crumbs.setAddress(DirectoryAddress::fromLocalPath(deep));
	QCoreApplication::processEvents();

	const auto texts = [&crumbs] {
		QStringList result;
		for (auto* segment : crumbs.findChildren<QToolButton*>(
			QStringLiteral("BreadCrumbSegment"))) {
			result.append(segment->text());
		}
		if (auto* current = crumbs.findChild<QLabel*>(
			QStringLiteral("BreadCrumbCurrent"))) {
			result.append(current->text());
		}
		return result;
	};

	// Весь путь влезает — ничего не сокращено.
	QVERIFY(texts().contains(QStringLiteral("very-long-directory-name-for-elision")));

	// Ширины хватает только на часть пути: сначала сокращаются длинные имена,
	// скрытия сегментов «...» ещё нет.
	crumbs.resize(420, 30);
	QCoreApplication::processEvents();

	auto* ellipsis = crumbs.findChild<QToolButton*>(
		QStringLiteral("BreadCrumbEllipsis"));
	QVERIFY(ellipsis);

	const QStringList shrunk = texts();
	QVERIFY(!shrunk.contains(QStringLiteral("very-long-directory-name-for-elision")));
	// Короткие имена (d0..d3) не сокращены.
	QVERIFY(shrunk.contains(QStringLiteral("d0")));
	QVERIFY(crumbs.minimumSizeHint().width() <= crumbs.width());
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

void TestDirectoryExplorer::testExplorerRibbonPanelsGroup() {
	DirectoryExplorerService service;
	DualExplorerDocument document(&service);

	auto* ribbon = document.findChild<DocumentRibbon*>();
	QVERIFY(ribbon);

	QStringList captions;
	for (auto* label : ribbon->findChildren<QLabel*>(
		QStringLiteral("RibbonGroupCaption"))) {
		captions.append(label->text());
	}

	// «Панели» — последняя группа ленты.
	const QStringList expected = { QStringLiteral("НАВИГАЦИЯ"),
		QStringLiteral("ДЕЙСТВИЯ"), QStringLiteral("ПОИСК"),
		QStringLiteral("ПАНЕЛИ") };
	QCOMPARE(captions, expected);

	// Новые действия ленты: адрес в другую панель, обмен адресами, вырезание.
	QVERIFY(findRibbonButton(&document,
		QStringLiteral("Копировать адрес в другую панель")));
	QVERIFY(findRibbonButton(&document, QStringLiteral("Поменять местами")));
	QVERIFY(findRibbonButton(&document, QStringLiteral("Вырезать")));

	bool hasCutShortcut = false;
	for (auto* shortcut : document.findChildren<QShortcut*>()) {
		if (shortcut->key() == QKeySequence(QStringLiteral("Ctrl+X"))) {
			hasCutShortcut = true;
		}
	}
	QVERIFY(hasCutShortcut);

	// У однопанельного документа группы «Панели» нет.
	SingleExplorerDocument single(&service);
	auto* singleRibbon = single.findChild<DocumentRibbon*>();
	QVERIFY(singleRibbon);
	captions.clear();
	for (auto* label : singleRibbon->findChildren<QLabel*>(
		QStringLiteral("RibbonGroupCaption"))) {
		captions.append(label->text());
	}
	const QStringList singleExpected = { QStringLiteral("НАВИГАЦИЯ"),
		QStringLiteral("ДЕЙСТВИЯ"), QStringLiteral("ПОИСК") };
	QCOMPARE(captions, singleExpected);
	QVERIFY(!findRibbonButton(&single, QStringLiteral("Поменять местами")));
}

void TestDirectoryExplorer::testExplorerPanelAddressActions() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("a")));
	QVERIFY(root.mkdir(QStringLiteral("b")));
	QVERIFY(root.mkdir(QStringLiteral("c")));

	const auto a = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("a")));
	const auto b = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("b")));
	const auto c = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("c")));

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	QVERIFY(document.navigate(0, a.toString()));
	QVERIFY(document.navigate(1, b.toString()));
	document.setActivePanel(0, false);

	auto* copyAddress = findRibbonButton(&document,
		QStringLiteral("Копировать адрес в другую панель"));
	auto* swap = findRibbonButton(&document, QStringLiteral("Поменять местами"));
	QVERIFY(copyAddress);
	QVERIFY(swap);

	// Адрес активной панели открывается в неактивной, файлы не копируются.
	copyAddress->mainButton()->click();
	QCOMPARE(document.rightPanel()->currentAddress(), a);

	document.navigate(0, c.toString());
	swap->mainButton()->click();
	QCOMPARE(document.leftPanel()->currentAddress(), a);
	QCOMPARE(document.rightPanel()->currentAddress(), c);
}

void TestDirectoryExplorer::testExplorerTitleFromDirectory() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	const auto one = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("two")));

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global,
		QStringLiteral("doc"));
	QVERIFY(context->setVariable(QStringLiteral("location.left"), one.toString()));
	QVERIFY(context->setVariable(QStringLiteral("location.right"), two.toString()));
	document.setContext(context);

	// Заголовок вкладки — каталог активной панели, а не «Проводник».
	QCOMPARE(document.title(), QStringLiteral("one"));
	QCOMPARE(context->variable(QStringLiteral("title")).toString(),
		QStringLiteral("one"));

	document.setActivePanel(1, false);
	QCOMPARE(document.title(), QStringLiteral("two"));

	// Явно заданный заголовок важнее каталога и переживает смену панели.
	QVERIFY(context->setVariable(QStringLiteral("title"),
		QStringLiteral("Своё имя")));
	QCOMPARE(document.title(), QStringLiteral("Своё имя"));
	document.setActivePanel(0, false);
	QCOMPARE(document.title(), QStringLiteral("Своё имя"));

	// Пустой заголовок возвращает имя каталога активной панели.
	QVERIFY(context->setVariable(QStringLiteral("title"), QString()));
	document.setActivePanel(1, false);
	QCOMPARE(document.title(), QStringLiteral("two"));

	// Заголовок, переданный при открытии (командой), не перекрывается.
	DualExplorerDocument titled(&service);
	auto titledGlobal = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("."));
	auto titledContext = std::make_shared<CommandContext>(nullptr, titledGlobal,
		QStringLiteral("titled"));
	QVERIFY(titledContext->setVariable(QStringLiteral("title"),
		QStringLiteral("Команда")));
	QVERIFY(titledContext->setVariable(QStringLiteral("location.left"),
		one.toString()));
	QVERIFY(titledContext->setVariable(QStringLiteral("location.right"),
		two.toString()));
	titled.setContext(titledContext);
	QCOMPARE(titled.title(), QStringLiteral("Команда"));
}

void TestDirectoryExplorer::testExplorerTitleUpdatesOnNavigation() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	const auto one = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("two")));

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global,
		QStringLiteral("doc"));
	document.setContext(context);

	// Заголовок должен следовать за каталогом активной панели не только при
	// восстановлении, но и при обычных переходах.
	document.navigate(0, one.toString());
	QCOMPARE(document.title(), QStringLiteral("one"));
	document.navigate(0, two.toString());
	QCOMPARE(document.title(), QStringLiteral("two"));
	QCOMPARE(context->variable(QStringLiteral("title")).toString(),
		QStringLiteral("two"));
}

void TestDirectoryExplorer::testExplorerTitleNotPinnedByTypeTitle() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	const auto one = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("one")));

	DirectoryExplorerService service;

	// WidgetZoneCommand передаёт документу заголовок типа из WidgetRegistry
	// («Проводник»/«Проводник (одна панель)»); он не должен считаться явным
	// заголовком и блокировать смену имени вкладки.
	DualExplorerDocument dual(&service);
	dual.setTitle(QStringLiteral("Проводник"));
	auto dualGlobal = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("."));
	auto dualContext = std::make_shared<CommandContext>(nullptr, dualGlobal,
		QStringLiteral("dual"));
	dual.setContext(dualContext);
	dual.navigate(0, one.toString());
	QCOMPARE(dual.title(), QStringLiteral("one"));

	SingleExplorerDocument single(&service);
	single.setTitle(QStringLiteral("Проводник (одна панель)"));
	auto singleGlobal = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("."));
	auto singleContext = std::make_shared<CommandContext>(nullptr, singleGlobal,
		QStringLiteral("single"));
	single.setContext(singleContext);
	single.navigate(0, one.toString());
	QCOMPARE(single.title(), QStringLiteral("one"));
}

void TestDirectoryExplorer::testExplorerCopySelectionConfirmed() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	const auto one = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("two")));

	QFile file(one.child(QStringLiteral("copy.txt")).nativePath());
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("copy");
	file.close();

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	QVERIFY(document.navigate(0, one.toString()));
	QVERIFY(document.navigate(1, two.toString()));
	document.setActivePanel(0, false);

	auto* tree = document.leftPanel()->tree();
	QVERIFY(tree->selectNode(one.child(QStringLiteral("copy.txt")).toString()));

	// confirmed == true: диалога нет, операция выполняется сразу.
	document.copySelection(true);
	QVERIFY(QTest::qWaitFor([&two] {
		return QFileInfo(two.child(QStringLiteral("copy.txt")).nativePath()).exists();
	}, 3000));
	QVERIFY(QFileInfo(one.child(QStringLiteral("copy.txt")).nativePath()).exists());
}

void TestDirectoryExplorer::testExplorerFunctionKeyBindings() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	const auto one = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("two")));

	QFile file(one.child(QStringLiteral("key.txt")).nativePath());
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("key");
	file.close();

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	QVERIFY(document.navigate(0, one.toString()));
	QVERIFY(document.navigate(1, two.toString()));
	document.setActivePanel(0, false);
	QVERIFY(document.leftPanel()->tree()->selectNode(
		one.child(QStringLiteral("key.txt")).toString()));

	// F5 — копирование в другую панель, как в Total Commander; Shift+F5 —
	// копирование в буфер обмена. Синтетическое нажатие зависит от активации
	// окна, поэтому проверяется связка «ярлык → действие».
	QMap<QString, QShortcut*> shortcuts;
	for (auto* shortcut : document.findChildren<QShortcut*>()) {
		shortcuts.insert(shortcut->key().toString(), shortcut);
	}
	QVERIFY(shortcuts.contains(QStringLiteral("F5")));
	QVERIFY(shortcuts.contains(QStringLiteral("Shift+F5")));

	// Сама операция покрыта testExplorerCopySelectionConfirmed().
	// Здесь важно только, что F5 ведёт в другую панель, а Shift+F5 — нет:
	// Shift+F5 кладёт ссылки в буфер обмена.
	QGuiApplication::clipboard()->clear();
	QVERIFY(QMetaObject::invokeMethod(shortcuts.value(QStringLiteral("Shift+F5")),
		"activated"));
	QCoreApplication::processEvents();
	QVERIFY(QGuiApplication::clipboard()->mimeData());
	QVERIFY(QGuiApplication::clipboard()->mimeData()->hasUrls());
	QVERIFY(!QFileInfo(two.child(QStringLiteral("key.txt")).nativePath()).exists());
}

void TestDirectoryExplorer::testExplorerMoveSelectionConfirmed() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	const auto one = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("two")));

	QFile file(one.child(QStringLiteral("move.txt")).nativePath());
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("move");
	file.close();

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	QVERIFY(document.navigate(0, one.toString()));
	QVERIFY(document.navigate(1, two.toString()));
	document.setActivePanel(0, false);

	auto* tree = document.leftPanel()->tree();
	QVERIFY(tree->selectNode(one.child(QStringLiteral("move.txt")).toString()));

	document.moveSelection(true);
	QVERIFY(QTest::qWaitFor([&one, &two] {
		return QFileInfo(two.child(QStringLiteral("move.txt")).nativePath()).exists()
			&& !QFileInfo(one.child(QStringLiteral("move.txt")).nativePath()).exists();
	}, 3000));
}

void TestDirectoryExplorer::testExplorerSelectionConfirmation() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	const auto one = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("two")));

	QFile file(one.child(QStringLiteral("copy.txt")).nativePath());
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("copy");
	file.close();

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	QVERIFY(document.navigate(0, one.toString()));
	QVERIFY(document.navigate(1, two.toString()));
	document.setActivePanel(0, false);

	auto* tree = document.leftPanel()->tree();
	QVERIFY(tree->selectNode(one.child(QStringLiteral("copy.txt")).toString()));

	// Диалог параметров: адреса показаны в полях и их можно править, как в
	// Total Commander. Отказ от диалога отменяет операцию.
	bool asked = false;
	QString sourcesText;
	QString targetText;
	// Страховка: не найденный диалог не должен подвесить тест. Таймер
	// снимается сразу после показа диалога, чтобы не сработать в другом тесте.
	auto* guard = new QTimer(this);
	guard->setSingleShot(true);
	connect(guard, &QTimer::timeout, this, [guard] {
		if (auto* dialog = QApplication::activeModalWidget()) {
			dialog->close();
		}
		guard->deleteLater();
	});
	guard->start(2000);

	QTimer::singleShot(0, [&asked, &sourcesText, &targetText, guard] {
		auto* dialog = qobject_cast<TransferDialog*>(
			QApplication::activeModalWidget());
		if (!dialog) {
			return;
		}
		asked = true;
		if (auto* sources = dialog->findChild<QPlainTextEdit*>(
				QStringLiteral("TransferSources"))) {
			sourcesText = sources->toPlainText();
		}
		if (auto* target = dialog->findChild<QLineEdit*>(
				QStringLiteral("TransferTarget"))) {
			targetText = target->text();
		}
		dialog->reject();
		guard->stop();
		guard->deleteLater();
	});

	document.copySelection();
	QVERIFY(asked);
	QVERIFY2(sourcesText.contains(QStringLiteral("copy.txt")),
		qPrintable(sourcesText));
	QCOMPARE(DirectoryAddress::parse(targetText.trimmed())->toString(),
		two.toString());
	QTest::qWait(200);
	QVERIFY(!QFileInfo(two.child(QStringLiteral("copy.txt")).nativePath()).exists());
}

void TestDirectoryExplorer::testExplorerCopyReportsFullPaths() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("one")));
	QVERIFY(root.mkdir(QStringLiteral("two")));

	const auto one = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("one")));
	const auto two = DirectoryAddress::fromLocalPath(root.filePath(QStringLiteral("two")));

	QFile file(one.child(QStringLiteral("report.txt")).nativePath());
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("report");
	file.close();

	ConsoleCaptureController controller;
	QSignalSpy output(&controller, &CommandController::outputRequested);

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(&controller, global,
		QStringLiteral("doc"));
	document.setContext(context);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	QVERIFY(document.navigate(0, one.toString()));
	QVERIFY(document.navigate(1, two.toString()));
	document.setActivePanel(0, false);
	QVERIFY(document.leftPanel()->tree()->selectNode(
		one.child(QStringLiteral("report.txt")).toString()));

	document.copySelection(true);
	QVERIFY(QTest::qWaitFor([&two] {
		return QFileInfo(two.child(QStringLiteral("report.txt")).nativePath()).exists();
	}, 3000));
	// Вывод идёт очередью: даём контроллеру доставить сообщения.
	QTest::qWait(100);

	QStringList lines;
	for (const auto& arguments : output) {
		lines.append(arguments.value(0).toString());
	}
	const QString text = lines.join(QLatin1Char('\n'));
	QVERIFY2(text.contains(one.child(QStringLiteral("report.txt")).toString()),
		qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("Скопировано элементов: 1")),
		qPrintable(text));
}

void TestDirectoryExplorer::testExplorerCutPaste() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("source")));
	QVERIFY(root.mkdir(QStringLiteral("target")));

	const auto source = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("source")));
	const auto target = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("target")));

	QFile file(source.child(QStringLiteral("cut.txt")).nativePath());
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("cut");
	file.close();

	QFile marker(target.child(QStringLiteral("marker.txt")).nativePath());
	QVERIFY(marker.open(QIODevice::WriteOnly));
	marker.write("marker");
	marker.close();

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);

	QVERIFY(document.navigate(0, source.toString()));
	auto* tree = document.leftPanel()->tree();
	QVERIFY(tree->selectNode(source.child(QStringLiteral("cut.txt")).toString()));

	QVERIFY(document.cutToSystemClipboard());

	auto* clipboard = QGuiApplication::clipboard();
	QVERIFY(clipboard);
	QVERIFY(clipboard->mimeData());
	QVERIFY(clipboard->mimeData()->hasUrls());
	QVERIFY(clipboard->mimeData()->hasFormat(
		QStringLiteral("application/x-mp-cut-files")));

	// Вставка из «вырезанного» буфера переносит файл, а не копирует.
	QVERIFY(document.navigate(0, target.toString()));
	QVERIFY(tree->selectNode(target.child(QStringLiteral("marker.txt")).toString()));
	QVERIFY(triggerNodeMenuAction(tree, QStringLiteral("Вставить из буфера обмена")));

	QVERIFY(!QFileInfo(source.child(QStringLiteral("cut.txt")).nativePath()).exists());
	QVERIFY(QFileInfo(target.child(QStringLiteral("cut.txt")).nativePath()).exists());

	// После вставки признак вырезания снят: в буфере обычные URL.
	QVERIFY(clipboard->mimeData());
	QVERIFY(clipboard->mimeData()->hasUrls());
	QVERIFY(!clipboard->mimeData()->hasFormat(
		QStringLiteral("application/x-mp-cut-files")));
}

void TestDirectoryExplorer::testExplorerColumnsSettings() {
	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	document.resize(900, 500);
	document.show();
	QTest::qWait(30);

	const auto groups = document.createPropertyGroups(&document);
	QCOMPARE(groups.size(), 4);
	auto* editor = qobject_cast<ExplorerColumnsEditor*>(groups.at(3).editor);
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
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("single")));
	const auto singleAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("single")));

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
	QCOMPARE(groups.size(), 4);
	QCOMPARE(groups.at(0).id, QStringLiteral("view"));
	QCOMPARE(groups.at(1).id, QStringLiteral("search"));
	QCOMPARE(groups.at(2).id, QStringLiteral("highlight"));
	QCOMPARE(groups.at(3).id, QStringLiteral("columns"));
	QVERIFY(qobject_cast<ExplorerColumnsEditor*>(groups.at(3).editor));

	// Заголовок однопанельного документа — тоже каталог активной панели.
	auto global = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global,
		QStringLiteral("doc"));
	QVERIFY(context->setVariable(QStringLiteral("location"), singleAddress.toString()));
	document.setContext(context);

	QCOMPARE(document.mainPanel()->currentAddress(), singleAddress);
	QCOMPARE(document.title(), QStringLiteral("single"));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(),
		singleAddress.toString());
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
	// Выделение видно в обеих панелях: при переключении не теряется место,
	// где остановился в каждой из них.
	QCOMPARE(document.leftPanel()->tree()->selectedNodes().size(), 1);
	QCOMPARE(document.rightPanel()->tree()->selectedNodes().size(), 1);

	// Активная панель видна по подсвеченной адресной строке (тема).
	auto* leftRow = document.leftPanel()->findChild<QWidget*>(
		QStringLiteral("DualExplorerAddressRow"));
	auto* rightRow = document.rightPanel()->findChild<QWidget*>(
		QStringLiteral("DualExplorerAddressRow"));
	QVERIFY(leftRow);
	QVERIFY(rightRow);
	QVERIFY(leftRow->property("active").toBool());
	QVERIFY(!rightRow->property("active").toBool());

	// Щелчок по пустому месту снимает выделение: операции без выбора
	// сообщают об ошибке, а не работают над случайным элементом.
	auto* leftTree = document.leftPanel()->tree();
	QVERIFY(leftTree->currentNode());
	QTest::mouseClick(leftTree->viewport(), Qt::LeftButton, Qt::NoModifier,
		leftTree->viewport()->rect().bottomLeft() + QPoint(2, -2));
	QTest::qWait(10);
	QVERIFY(!leftTree->currentNode());
	QCOMPARE(leftTree->selectedNodes().size(), 0);

	// Tab из дерева активной панели переключает панель и переносит фокус.
	document.leftPanel()->tree()->setFocus(Qt::OtherFocusReason);
	QTest::keyClick(document.leftPanel()->tree(), Qt::Key_Tab);
	QCOMPARE(document.activePanelIndex(), 1);
	QCOMPARE(document.leftPanel()->tree()->selectedNodes().size(), 0);
	QCOMPARE(document.rightPanel()->tree()->selectedNodes().size(), 1);
	QVERIFY(document.rightPanel()->tree()->hasFocus());

	QTest::keyClick(document.rightPanel()->tree(), Qt::Key_Backtab);
	QCOMPARE(document.activePanelIndex(), 0);
	// Возврат в панель даёт текущий элемент даже после снятия выбора: у
	// активной панели он есть всегда, иначе команды некуда применять.
	QCOMPARE(document.leftPanel()->tree()->selectedNodes().size(), 1);
	QCOMPARE(document.rightPanel()->tree()->selectedNodes().size(), 1);

	// Возврат в панель ставит курсор на тот элемент, который был выбран
	// перед уходом, а не на первую строку.
	QFile second(root.filePath(QStringLiteral("left/second.txt")));
	QVERIFY(second.open(QIODevice::WriteOnly));
	second.write("second");
	second.close();
	QVERIFY(document.leftPanel()->refresh());
	auto* model = static_cast<DrillDownTreeModel*>(document.leftPanel()->tree()->model());
	QVERIFY(model);
	QVariant secondId;
	for (int row = 0; row < model->rowCount(); row++) {
		const auto node = model->nodeAt(row);
		if (node && node->name() == QStringLiteral("second.txt")) {
			secondId = node->id();
		}
	}
	QVERIFY(secondId.isValid());
	QVERIFY(document.leftPanel()->tree()->selectNode(secondId));

	document.setActivePanel(1, false);
	document.setActivePanel(0, false);
	QVERIFY(document.leftPanel()->tree()->currentNode());
	QCOMPARE(document.leftPanel()->tree()->currentNode()->name(),
		QStringLiteral("second.txt"));

	const auto groups = document.createPropertyGroups(&document);
	QCOMPARE(groups.size(), 4);
	QCOMPARE(groups.at(0).id, QStringLiteral("view"));
	auto* properties = qobject_cast<PropertiesListWidget*>(groups.at(0).editor);
	QVERIFY(properties);
	QVERIFY(properties->propertyIds().contains(QStringLiteral("showHidden")));
	QVERIFY(properties->propertyIds().contains(QStringLiteral("history.depth")));

	// Параметры поиска — те же поля, что и в строке поиска.
	QCOMPARE(groups.at(1).id, QStringLiteral("search"));
	QCOMPARE(groups.at(1).title, QStringLiteral("Параметры поиска"));
	auto* searchProperties = qobject_cast<PropertiesListWidget*>(groups.at(1).editor);
	QVERIFY(searchProperties);
	for (const auto& id : { QStringLiteral("search.byName"),
		QStringLiteral("search.byContents"), QStringLiteral("search.pattern"),
		QStringLiteral("search.case"), QStringLiteral("search.files"),
		QStringLiteral("search.dirs"), QStringLiteral("search.recursive") }) {
		QVERIFY2(searchProperties->propertyIds().contains(id), qPrintable(id));
	}
	QVERIFY(!searchProperties->propertyIds().contains(QStringLiteral("search.highlight")));

	// Параметры подсветки — отдельная группа с тем же набором, но без
	// рекурсии: подсветка всегда работает на текущем уровне.
	QCOMPARE(groups.at(2).id, QStringLiteral("highlight"));
	QCOMPARE(groups.at(2).title, QStringLiteral("Параметры подсветки"));
	auto* highlightProperties = qobject_cast<PropertiesListWidget*>(
		groups.at(2).editor);
	QVERIFY(highlightProperties);
	for (const auto& id : { QStringLiteral("highlight.byName"),
		QStringLiteral("highlight.byContents"), QStringLiteral("highlight.pattern"),
		QStringLiteral("highlight.case"), QStringLiteral("highlight.files"),
		QStringLiteral("highlight.dirs") }) {
		QVERIFY2(highlightProperties->propertyIds().contains(id), qPrintable(id));
	}
	QVERIFY(!highlightProperties->propertyIds().contains(
		QStringLiteral("highlight.recursive")));

	QCOMPARE(groups.at(3).id, QStringLiteral("columns"));
	auto* columnsEditor = qobject_cast<ExplorerColumnsEditor*>(groups.at(3).editor);
	QVERIFY(columnsEditor);
	QVERIFY(!columnsEditor->columns().isEmpty());
}

void TestDirectoryExplorer::testSearchQuery() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("sub")));

	QFile notes(root.filePath(QStringLiteral("notes.txt")));
	QVERIFY(notes.open(QIODevice::WriteOnly));
	notes.write("Hello\nWorld");
	notes.close();

	QFile nested(root.filePath(QStringLiteral("sub/other.log")));
	QVERIFY(nested.open(QIODevice::WriteOnly));
	QVERIFY(nested.write("hello world") > 0);
	nested.close();

	for (const auto& name : { QStringLiteral("rata.htm"), QStringLiteral("rabota.htm"),
		QStringLiteral("rta.htm") }) {
		QFile file(root.filePath(name));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("page");
		file.close();
	}
	QFile binary(root.filePath(QStringLiteral("blob.bin")));
	QVERIFY(binary.open(QIODevice::WriteOnly));
	binary.write(QByteArray("\0\1\2payload", 10));
	binary.close();

	DirectoryExplorerService service;
	DirectorySearchService search(&service);
	const auto address = DirectoryAddress::fromLocalPath(temporary.path());
	QString error;

	// По имени: находит только совпавший элемент.
	DirectorySearchQuery query;
	query.text = QStringLiteral("notes");
	auto found = search.search(address, query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 1);
	QCOMPARE(found.first().name, QStringLiteral("notes.txt"));

	// По содержимому: упрощённое выражение понимает `\n`.
	query.byName = false;
	query.byContents = true;
	query.pattern = DirectorySearchPattern::Simplified;
	query.text = QStringLiteral("hello\\nworld");
	found = search.search(address, query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 1);
	QCOMPARE(found.first().name, QStringLiteral("notes.txt"));

	// Учёт регистра отключает совпадение.
	query.caseSensitive = true;
	found = search.search(address, query, {}, error);
	QCOMPARE(found.size(), 0);

	// Без учёта регистра — снова совпадает.
	query.caseSensitive = false;
	found = search.search(address, query, {}, error);
	QCOMPARE(found.size(), 1);

	// Бинарные файлы по содержимому не ищутся.
	query.pattern = DirectorySearchPattern::Plain;
	query.text = QStringLiteral("payload");
	found = search.search(address, query, {}, error);
	QCOMPARE(found.size(), 0);

	// Regex по имени.
	DirectorySearchQuery regex;
	regex.pattern = DirectorySearchPattern::Regex;
	regex.text = QStringLiteral("^(notes|other)\\.(txt|log)$");
	found = search.search(address, regex, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 1);   // нерекурсивно виден только notes.txt

	regex.recursive = true;
	found = search.search(address, regex, {}, error);
	QCOMPARE(found.size(), 2);

	// Упрощённое выражение: `*` — любая последовательность символов или ни
	// одной, поэтому `ra*ta.htm` находит `rata.htm` и `rabota.htm`.
	DirectorySearchQuery wildcard;
	wildcard.pattern = DirectorySearchPattern::Simplified;
	wildcard.text = QStringLiteral("ra*ta.htm");
	found = search.search(address, wildcard, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 2);

	// Звёздочка может не заменить ни одного символа.
	wildcard.text = QStringLiteral("rata.*");
	found = search.search(address, wildcard, {}, error);
	QCOMPARE(found.size(), 1);
	QCOMPARE(found.first().name, QStringLiteral("rata.htm"));

	// Некорректное выражение — ошибка запроса, а не пустой результат.
	regex.text = QStringLiteral("[");
	found = search.search(address, regex, {}, error);
	QVERIFY(found.isEmpty());
	QVERIFY(!error.isEmpty());

	// Прогресс умеет прекращать поиск.
	DirectorySearchQuery many;
	many.text = QStringLiteral("e");
	int steps = 0;
	found = search.search(address, many,
		[&steps](int, int, const QString&) {
			steps++;
			return steps < 2;
		}, error);
	QVERIFY(steps >= 2);
	QVERIFY(error.isEmpty());
}

void TestDirectoryExplorer::testSearchOperationMatchesDirectories() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("sub")));
	QVERIFY(root.mkdir(QStringLiteral("sub/subdir")));

	for (const auto& path : { QStringLiteral("subdir.txt"), QStringLiteral("other.txt"),
		QStringLiteral("sub/sub.txt") }) {
		QFile file(root.filePath(path));
		QVERIFY(file.open(QIODevice::WriteOnly));
		QVERIFY(file.write("text") > 0);
		file.close();
	}

	DirectoryExplorerService service;
	DirectorySearchOperation operation(&service, nullptr);

	DirectoryEntryList found;
	QString error;
	bool finished = false;
	QObject::connect(&operation, &DirectorySearchOperation::finished, &operation,
		[&found, &error, &finished](const DirectoryEntryList& entries, bool cancelled,
			const QString& searchError) {
			found = entries;
			error = searchError;
			finished = !cancelled;
		});

	const auto hasEntry = [&found](const QString& name, bool directory) {
		return std::any_of(found.cbegin(), found.cend(),
			[&name, directory](const DirectoryEntry& entry) {
				return entry.name == name && entry.isDirectory == directory;
			});
	};

	// По имени на текущем уровне: каталог с подходящим именем — такой же
	// результат поиска, как файл (это же используется для подсветки).
	DirectorySearchQuery query;
	query.text = QStringLiteral("sub");
	operation.start(DirectoryAddress::fromLocalPath(temporary.path()), query);
	QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 2);
	QVERIFY(hasEntry(QStringLiteral("sub"), true));
	QVERIFY(hasEntry(QStringLiteral("subdir.txt"), false));

	// Рекурсивно: подходящий каталог попадает в результаты и раскрывается,
	// вложенный каталог с подходящим именем тоже находится.
	finished = false;
	found.clear();
	query.recursive = true;
	query.text = QStringLiteral("sub");
	operation.start(DirectoryAddress::fromLocalPath(temporary.path()), query);
	QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 4);
	QVERIFY(hasEntry(QStringLiteral("sub"), true));
	QVERIFY(hasEntry(QStringLiteral("sub.txt"), false));
	QVERIFY(hasEntry(QStringLiteral("subdir"), true));
	QVERIFY(hasEntry(QStringLiteral("subdir.txt"), false));

	// Поиск по содержимому каталоги не проверяет: они не читаются.
	finished = false;
	found.clear();
	query.recursive = true;
	query.byName = false;
	query.byContents = true;
	query.text = QStringLiteral("text");
	operation.start(DirectoryAddress::fromLocalPath(temporary.path()), query);
	QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(!found.isEmpty());
	QVERIFY(std::none_of(found.cbegin(), found.cend(),
		[](const DirectoryEntry& entry) { return entry.isDirectory; }));
}

void TestDirectoryExplorer::testExplorerSearchPanel() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("sub")));

	for (const auto& path : { QStringLiteral("alpha.txt"), QStringLiteral("beta.txt"),
		QStringLiteral("sub/gamma.txt") }) {
		QFile file(root.filePath(path));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("text");
		file.close();
	}

	DirectoryExplorerService service;
	DualExplorerPanel panel(&service);
	QVERIFY(panel.navigateTo(DirectoryAddress::fromLocalPath(temporary.path())));

	// Подсветка по имени на текущем уровне: список не меняется.
	QString error;
	DirectorySearchQuery query;
	query.text = QStringLiteral("alpha");
	QCOMPARE(panel.highlightMatches(query, error), 1);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(!panel.isShowingSearchResults());
	QCOMPARE(panel.tree()->highlightedIds().size(), 1);
	QCOMPARE(panel.tree()->model()->rowCount(), 3);

	// Подсветка не рекурсивна: `gamma` лежит во вложенном каталоге.
	query.text = QStringLiteral("gamma");
	QCOMPARE(panel.highlightMatches(query, error), 0);

	// Результаты поиска заменяют список панели.
	query.text = QStringLiteral(".txt");
	query.recursive = true;
	DirectorySearchAddress search;
	search.root = panel.currentAddress();
	search.query = query;
	DirectorySearchService searchService(&service);
	const auto found = searchService.search(search.root, search.query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(panel.showSearchResults(search, found));
	QVERIFY(panel.isShowingSearchResults());
	// Адрес результатов — web-запрос `search://каталог?pattern=...&параметры`.
	QVERIFY(panel.addressText().startsWith(QStringLiteral("search://")));
	QVERIFY(panel.addressText().contains(QStringLiteral("?pattern=.txt&")));
	QCOMPARE(panel.searchTitle(), QStringLiteral("search:%1")
		.arg(DirectoryAddress::fromLocalPath(temporary.path()).fileName()));
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(panel.isShowingSearchResults());
	QCOMPARE(panel.tree()->model()->rowCount(), 3);
	QCOMPARE(panel.tree()->highlightedIds().size(), 0);

	// Найденное несёт собственный адрес: элемент из вложенного каталога
	// активируется по своему пути, а не по корню поиска.
	// Модель дерева несёт узлы уровня: у каждого свой адрес.
	auto* model = static_cast<DrillDownTreeModel*>(panel.tree()->model());
	QVERIFY(model);
	bool nestedFound = false;
	for (int row = 0; row < model->rowCount(); row++) {
		const auto node = model->nodeAt(row);
		if (node && node->name() == QStringLiteral("gamma.txt")) {
			nestedFound = true;
			QVERIFY(node->properties().value(QStringLiteral("address")).toString()
				.endsWith(QStringLiteral("sub/gamma.txt")));
		}
	}
	QVERIFY(nestedFound);

	// «Назад» из результатов — снова каталог, где искали; «Вперёд»
	// возвращает параметры поиска и его результаты.
	QVERIFY(panel.goBack());
	QVERIFY(!panel.isShowingSearchResults());
	QCOMPARE(panel.tree()->model()->rowCount(), 3);
	QVERIFY(panel.hasPendingSearch());
	// «Вперёд» просит документ повторить поиск: здесь её роль играет
	// синхронный вызов сервиса.
	QObject::connect(&panel, &DualExplorerPanel::searchRestoreRequested, &panel,
		[&panel, &service](const DirectorySearchAddress& search) {
			DirectorySearchService searchService(&service);
			QString restoreError;
			const auto restored = searchService.search(search.root, search.query, {},
				restoreError);
			panel.showSearchResults(search, restored);
		});
	QVERIFY(panel.goForward());
	QVERIFY(panel.isShowingSearchResults());
	QCOMPARE(panel.tree()->model()->rowCount(), 3);
	QVERIFY(panel.goBack());
	QVERIFY(!panel.isShowingSearchResults());

	// Снятие подсветки очищает отметки.
	panel.clearHighlight();
	QCOMPARE(panel.tree()->highlightedIds().size(), 0);
	QCOMPARE(panel.highlightedCount(), 0);
}

void TestDirectoryExplorer::testRibbonSearchProperties() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	QVERIFY(document.navigate(0, DirectoryAddress::fromLocalPath(temporary.path()).toString()));

	// Параметры поиска и подсветки — маленькие значки на своих кнопках, а не
	// отдельные большие кнопки в ленте.
	RibbonButton* searchButton = nullptr;
	RibbonButton* highlightButton = nullptr;
	for (auto* button : document.findChildren<RibbonButton*>()) {
		QVERIFY2(button->label() != QStringLiteral("⚙"),
			"в ленте не должно быть отдельной кнопки параметров");
		if (button->propertiesGroup() == QLatin1String("search")) {
			searchButton = button;
		}
		else if (button->propertiesGroup() == QLatin1String("highlight")) {
			highlightButton = button;
		}
	}
	QVERIFY(searchButton);
	QVERIFY(highlightButton);
	QVERIFY(searchButton->propertiesButton());
	QVERIFY(highlightButton->propertiesButton());

	// Кнопка показывает состояние поиска: подсвечена, пока строка открыта в
	// её режиме.
	QVERIFY(searchButton->isCheckable());
	QVERIFY(highlightButton->isCheckable());
	document.leftPanel()->tree()->setFocus(Qt::OtherFocusReason);
	searchButton->setChecked(true);
	QVERIFY(!document.findChild<SearchBar*>()->isHidden());
	QVERIFY(searchButton->isChecked());
	QVERIFY(!highlightButton->isChecked());
	searchButton->setChecked(false);
	QVERIFY(document.findChild<SearchBar*>()->isHidden());
	QVERIFY(!searchButton->isChecked());

	// Кнопка подсветки открывает ту же строку в своём режиме.
	highlightButton->setChecked(true);
	QVERIFY(!document.findChild<SearchBar*>()->isHidden());
	QVERIFY(highlightButton->isChecked());
	QVERIFY(!searchButton->isChecked());
	highlightButton->setChecked(false);
	QVERIFY(document.findChild<SearchBar*>()->isHidden());
	QVERIFY(!highlightButton->isChecked());

	QSignalSpy requested(searchButton, &RibbonButton::propertiesRequested);
	searchButton->propertiesButton()->click();
	QCOMPARE(requested.count(), 1);
	QCOMPARE(requested.at(0).at(0).toString(), QStringLiteral("search"));

	QSignalSpy highlightRequested(highlightButton, &RibbonButton::propertiesRequested);
	highlightButton->propertiesButton()->click();
	QCOMPARE(highlightRequested.count(), 1);
	QCOMPARE(highlightRequested.at(0).at(0).toString(), QStringLiteral("highlight"));
}

void TestDirectoryExplorer::testSearchAndHighlightSeparate() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	for (const auto& name : { QStringLiteral("a.txt"), QStringLiteral("sub/b.txt") }) {
		QDir(root.path()).mkpath(QFileInfo(name).path());
		QFile file(root.filePath(name));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("text with a");
		file.close();
	}

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));
	document.setContext(context);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);
	QVERIFY(document.navigate(0, DirectoryAddress::fromLocalPath(temporary.path()).toString()));

	auto* bar = document.findChild<SearchBar*>();
	QVERIFY(bar);
	QCOMPARE(document.findChildren<SearchBar*>().size(), 1);

	RibbonButton* searchButton = nullptr;
	RibbonButton* highlightButton = nullptr;
	for (auto* button : document.findChildren<RibbonButton*>()) {
		if (button->propertiesGroup() == QLatin1String("search")) {
			searchButton = button;
		}
		else if (button->propertiesGroup() == QLatin1String("highlight")) {
			highlightButton = button;
		}
	}
	QVERIFY(searchButton);
	QVERIFY(highlightButton);
	QVERIFY(searchButton->isCheckable());
	QVERIFY(highlightButton->isCheckable());
	QVERIFY(searchButton->label() != highlightButton->label());

	// 1. Поиск по умолчанию не рекурсивный: панель заполняется только тем,
	// что найдено в текущей папке (вложенный b.txt не попадает).
	searchButton->setChecked(true);
	QVERIFY(bar->isVisible());
	QVERIFY(searchButton->isChecked());
	QVERIFY(!highlightButton->isChecked());

	bar->input()->setText(QStringLiteral("txt"));
	QTRY_VERIFY_WITH_TIMEOUT(document.leftPanel()->isShowingSearchResults(), 5000);
	QCOMPARE(document.leftPanel()->tree()->model()->rowCount(), 1);
	QVERIFY(context->variable(QStringLiteral("search.visible")).toBool());
	QVERIFY(!context->variable(QStringLiteral("highlight.visible")).toBool());
	QVERIFY(!context->variable(QStringLiteral("search.recursive")).toBool());
	QVERIFY(context->variable(QStringLiteral("search.files")).toBool());
	QVERIFY(context->variable(QStringLiteral("search.dirs")).toBool());
	QVERIFY(!context->hasVariable(QStringLiteral("search.highlight")));

	// 2. Рекурсивный поиск добавляет вложенный файл.
	context->setVariable(QStringLiteral("search.recursive"), true);
	QTRY_COMPARE_WITH_TIMEOUT(document.leftPanel()->tree()->model()->rowCount(), 2, 5000);
	QVERIFY(context->variable(QStringLiteral("search.recursive")).toBool());

	// 3. Подсветка — отдельное действие в той же строке: результаты
	// закрываются, панель возвращается в каталог и помечает найденное.
	highlightButton->setChecked(true);
	QVERIFY(bar->isVisible());
	QVERIFY(!searchButton->isChecked());
	QVERIFY(highlightButton->isChecked());
	QVERIFY(!document.leftPanel()->isShowingSearchResults());
	QTRY_COMPARE_WITH_TIMEOUT(document.leftPanel()->highlightedCount(), 1, 5000);
	QVERIFY(context->variable(QStringLiteral("highlight.visible")).toBool());
	QVERIFY(!context->variable(QStringLiteral("search.visible")).toBool());

	// Параметры поиска при этом не изменились: режимы независимы.
	QVERIFY(context->variable(QStringLiteral("search.recursive")).toBool());

	// 4. Параметры подсветки меняются отдельно от поиска.
	context->setVariable(QStringLiteral("highlight.files"), false);
	QTRY_COMPARE_WITH_TIMEOUT(document.leftPanel()->highlightedCount(), 0, 5000);
	QVERIFY(context->variable(QStringLiteral("search.files")).toBool());
	context->setVariable(QStringLiteral("highlight.files"), true);
	QTRY_COMPARE_WITH_TIMEOUT(document.leftPanel()->highlightedCount(), 1, 5000);
	QVERIFY(context->variable(QStringLiteral("search.byName")).toBool());
	QVERIFY(!context->variable(QStringLiteral("search.byContents")).toBool());

	// 5. Обратно к поиску: подсветка снимается, результаты — по своим
	// параметрам (рекурсия осталась включённой).
	searchButton->setChecked(true);
	QVERIFY(!highlightButton->isChecked());
	QCOMPARE(document.leftPanel()->highlightedCount(), 0);
	QTRY_VERIFY_WITH_TIMEOUT(document.leftPanel()->isShowingSearchResults(), 5000);
	QTRY_COMPARE_WITH_TIMEOUT(document.leftPanel()->tree()->model()->rowCount(), 2, 5000);

	// 6. Закрытие строки снимает и результаты, и подсветку.
	searchButton->setChecked(false);
	QVERIFY(!bar->isVisible());
	QVERIFY(!document.leftPanel()->isShowingSearchResults());
	QVERIFY(!context->variable(QStringLiteral("search.visible")).toBool());
	QVERIFY(!context->variable(QStringLiteral("highlight.visible")).toBool());
}

void TestDirectoryExplorer::testSearchFillsPanelNonRecursive() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("sub")));
	for (const auto& name : { QStringLiteral("alpha.txt"), QStringLiteral("beta.log"),
		QStringLiteral("sub/gamma.txt") }) {
		QFile file(root.filePath(name));
		QVERIFY(file.open(QIODevice::WriteOnly));
		QVERIFY(file.write("text") > 0);
		file.close();
	}

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));
	document.setContext(context);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);
	QVERIFY(document.navigate(0, DirectoryAddress::fromLocalPath(temporary.path()).toString()));

	auto* bar = document.findChild<SearchBar*>();
	QVERIFY(bar);

	// Ctrl+F открывает поиск (не подсветку) и заполняет панель найденным.
	document.leftPanel()->tree()->setFocus(Qt::OtherFocusReason);
	QTest::keyClick(&document, Qt::Key_F, Qt::ControlModifier);
	QVERIFY(bar->isVisible());
	bar->input()->setText(QStringLiteral("txt"));

	QTRY_VERIFY_WITH_TIMEOUT(document.leftPanel()->isShowingSearchResults(), 5000);
	auto* model = static_cast<DrillDownTreeModel*>(document.leftPanel()->tree()->model());
	QVERIFY(model);
	QCOMPARE(model->rowCount(), 1);
	QVERIFY(model->nodeAt(0));
	QCOMPARE(model->nodeAt(0)->name(), QStringLiteral("alpha.txt"));

	// Файлы и папки в результатах: запрос по имени каталога тоже попадает
	// в список.
	bar->input()->setText(QStringLiteral("sub"));
	QTRY_VERIFY_WITH_TIMEOUT(static_cast<DrillDownTreeModel*>(
		document.leftPanel()->tree()->model())->nodeAt(0)
			&& static_cast<DrillDownTreeModel*>(document.leftPanel()->tree()->model())
				->nodeAt(0)->name() == QStringLiteral("sub"), 5000);
	auto* results = static_cast<DrillDownTreeModel*>(
		document.leftPanel()->tree()->model());
	QCOMPARE(results->rowCount(), 1);
	QVERIFY(results->nodeAt(0)->properties().value(
		DrillDownNodeProperty::isDirectory()).toBool());

	// Строкой можно управлять через контекст: `search.visible` открывает и
	// закрывает её в режиме поиска.
	context->setVariable(QStringLiteral("search.visible"), false);
	QVERIFY(bar->isHidden());
	QVERIFY(!document.leftPanel()->isShowingSearchResults());
	context->setVariable(QStringLiteral("search.visible"), true);
	QVERIFY(bar->isVisible());
	QTRY_VERIFY_WITH_TIMEOUT(document.leftPanel()->isShowingSearchResults(), 5000);
}


void TestDirectoryExplorer::testSearchFilesAndDirectoriesFilters() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("docs")));
	QVERIFY(root.mkdir(QStringLiteral("src")));

	for (const auto& name : { QStringLiteral("root.txt"),
		QStringLiteral("docs/readme.txt"), QStringLiteral("src/main.cpp") }) {
		QFile file(root.filePath(name));
		QVERIFY(file.open(QIODevice::WriteOnly));
		QVERIFY(file.write("hello") > 0);
		file.close();
	}

	// По умолчанию ищутся и файлы, и каталоги.
	DirectorySearchQuery defaults;
	QVERIFY(defaults.byFiles);
	QVERIFY(defaults.byDirectories);
	defaults.text = QStringLiteral("x");
	QVERIFY(defaults.isValid());
	defaults.byDirectories = false;
	QVERIFY(defaults.isValid());
	defaults.byFiles = false;
	QVERIFY(!defaults.isValid());

	DirectoryExplorerService service;
	DirectorySearchService search(&service);
	const auto address = DirectoryAddress::fromLocalPath(temporary.path());
	QString error;

	// Имя `o`: каталог docs и файл root.txt на текущем уровне.
	DirectorySearchQuery query;
	query.text = QStringLiteral("o");
	auto found = search.search(address, query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 2);

	// Только файлы: каталог из результатов уходит.
	query.byDirectories = false;
	found = search.search(address, query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 1);
	QCOMPARE(found.first().name, QStringLiteral("root.txt"));
	QVERIFY(!found.first().isDirectory);

	// Только каталоги: файл из результатов уходит.
	query.byDirectories = true;
	query.byFiles = false;
	found = search.search(address, query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 1);
	QCOMPARE(found.first().name, QStringLiteral("docs"));
	QVERIFY(found.first().isDirectory);

	// Содержимое ищется только у файлов: при выключенных файлах запрос
	// некорректен, при включённых — каталоги не проверяются.
	query.byFiles = true;
	query.byName = false;
	query.byContents = true;
	query.recursive = true;
	query.text = QStringLiteral("hello");
	found = search.search(address, query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(found.size(), 3);
	QVERIFY(std::none_of(found.cbegin(), found.cend(),
		[](const DirectoryEntry& entry) { return entry.isDirectory; }));

	query.byFiles = false;
	QVERIFY(!query.isValid());

	// Фоновый обход (тот же набор правил) повторяет фильтры.
	DirectorySearchOperation operation(&service, nullptr);
	DirectoryEntryList asyncFound;
	bool finished = false;
	QObject::connect(&operation, &DirectorySearchOperation::finished, &operation,
		[&asyncFound, &finished](const DirectoryEntryList& entries, bool cancelled,
			const QString&) {
			asyncFound = entries;
			finished = !cancelled;
		});

	DirectorySearchQuery asyncQuery;
	asyncQuery.text = QStringLiteral("o");
	asyncQuery.byFiles = false;
	operation.start(address, asyncQuery);
	QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
	QCOMPARE(asyncFound.size(), 1);
	QCOMPARE(asyncFound.first().name, QStringLiteral("docs"));
	QVERIFY(asyncFound.first().isDirectory);
}

void TestDirectoryExplorer::testSearchAddressParse() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	const auto root = DirectoryAddress::fromLocalPath(temporary.path());
	const auto encodedRoot = QString::fromUtf8(QUrl::toPercentEncoding(root.toString()));

	// Адрес поиска — web-запрос: каталог, затем `?pattern=...&параметры`.
	DirectorySearchAddress address;
	address.root = root;
	address.query.text = QStringLiteral("a b|c");
	address.query.byName = false;
	address.query.byContents = true;
	address.query.pattern = DirectorySearchPattern::Regex;
	address.query.caseSensitive = true;
	address.query.recursive = true;
	address.query.byFiles = false;

	const auto text = address.toString();
	QVERIFY(text.startsWith(QStringLiteral("search://")));
	QVERIFY(text.contains(QStringLiteral("?pattern=a%20b%7Cc&")));
	QVERIFY(text.contains(QStringLiteral("&mode=regex&")));
	QVERIFY(text.contains(QStringLiteral("&recursive=1&")));
	const auto parsed = DirectorySearchAddress::parse(text);
	QVERIFY(parsed);
	QCOMPARE(parsed->root.toString(), root.toString());
	QCOMPARE(parsed->query.text, QStringLiteral("a b|c"));
	QVERIFY(!parsed->query.byName);
	QVERIFY(parsed->query.byContents);
	QCOMPARE(parsed->query.pattern, DirectorySearchPattern::Regex);
	QVERIFY(parsed->query.caseSensitive);
	QVERIFY(parsed->query.recursive);
	QVERIFY(!parsed->query.byFiles);
	QVERIFY(parsed->query.byDirectories);
	QVERIFY(parsed->extraParameters.isEmpty());
	QCOMPARE(parsed->title(), QStringLiteral("search:%1").arg(root.fileName()));

	// Без параметров — значения по умолчанию: имя, текст, файлы и каталоги,
	// без рекурсии и содержимого.
	const auto defaults = DirectorySearchAddress::parse(
		QStringLiteral("search://%1?pattern=q").arg(encodedRoot));
	QVERIFY(defaults);
	QCOMPARE(defaults->query.text, QStringLiteral("q"));
	QVERIFY(defaults->query.byName);
	QVERIFY(!defaults->query.byContents);
	QCOMPARE(defaults->query.pattern, DirectorySearchPattern::Plain);
	QVERIFY(!defaults->query.caseSensitive);
	QVERIFY(!defaults->query.recursive);
	QVERIFY(defaults->query.byFiles);
	QVERIFY(defaults->query.byDirectories);

	// Флаги можно писать без значения, а неизвестные параметры и массивы
	// сохраняются и переживают повторную сборку адреса.
	const auto custom = DirectorySearchAddress::parse(
		QStringLiteral("search://%1?pattern=a%26b*&name&contents=0&mode=simplified"
			"&case=true&recursive&files=0&dirs&param1=val&param2"
			"&list[0]=x&list[1]=y").arg(encodedRoot));
	QVERIFY(custom);
	QCOMPARE(custom->query.text, QStringLiteral("a&b*"));
	QVERIFY(custom->query.byName);
	QVERIFY(!custom->query.byContents);
	QCOMPARE(custom->query.pattern, DirectorySearchPattern::Simplified);
	QVERIFY(custom->query.caseSensitive);
	QVERIFY(custom->query.recursive);
	QVERIFY(!custom->query.byFiles);
	QVERIFY(custom->query.byDirectories);
	QCOMPARE(custom->extraParameters.value(QStringLiteral("param1")),
		QStringList({ QStringLiteral("val") }));
	QCOMPARE(custom->extraParameters.value(QStringLiteral("param2")),
		QStringList({ QString() }));
	QCOMPARE(custom->extraParameters.value(QStringLiteral("list")),
		QStringList({ QStringLiteral("x"), QStringLiteral("y") }));

	const auto roundTrip = DirectorySearchAddress::parse(custom->toString());
	QVERIFY(roundTrip);
	QCOMPARE(roundTrip->query.text, custom->query.text);
	QCOMPARE(roundTrip->extraParameters.value(QStringLiteral("list")),
		QStringList({ QStringLiteral("x"), QStringLiteral("y") }));
	QVERIFY(custom->toString().contains(QStringLiteral("&list[0]=x&list[1]=y")));

	// Не адрес поиска и адрес без каталога не разбираются.
	QVERIFY(!DirectorySearchAddress::parse(root.toString()));
	QVERIFY(!DirectorySearchAddress::parse(QStringLiteral("search://?pattern=q")));
}

void TestDirectoryExplorer::testExplorerSearchBar() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	for (const auto& name : { QStringLiteral("alpha.txt"), QStringLiteral("beta.txt") }) {
		QFile file(root.filePath(name));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("text");
		file.close();
	}

	DirectoryExplorerService service;
	DualExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));
	document.setContext(context);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);
	QVERIFY(document.navigate(0, DirectoryAddress::fromLocalPath(temporary.path()).toString()));

	auto* bar = document.findChild<SearchBar*>();
	QVERIFY(bar);
	QVERIFY(!bar->isVisible());

	// На строке поиска только поле, счётчик, параметры и закрытие: остальные
	// параметры живут в панели свойств.
	QVERIFY(!document.findChild<QComboBox*>(QStringLiteral("ExplorerSearchScope")));
	QVERIFY(!document.findChild<QComboBox*>(QStringLiteral("ExplorerSearchPattern")));
	QVERIFY(!document.findChild<QComboBox*>(QStringLiteral("ExplorerSearchMode")));
	QVERIFY(!document.findChild<QToolButton*>(QStringLiteral("ExplorerSearchCase")));
	QVERIFY(!document.findChild<QToolButton*>(QStringLiteral("ExplorerSearchRecursive")));

	// Alt+символ открывает строку в режиме подсветки: символ сразу попадает
	// в поле, а список панели остаётся прежним.
	document.leftPanel()->tree()->setFocus(Qt::OtherFocusReason);
	QTest::keyClick(document.leftPanel()->tree(), Qt::Key_A, Qt::AltModifier);
	QVERIFY(bar->isVisible());
	QCOMPARE(bar->input()->text(), QStringLiteral("a"));
	QTRY_COMPARE_WITH_TIMEOUT(document.leftPanel()->highlightedCount(), 2, 5000);
	QCOMPARE(bar->counter()->text(), QStringLiteral("-/2"));
	QVERIFY(context->variable(QStringLiteral("highlight.visible")).toBool());
	QVERIFY(!context->variable(QStringLiteral("search.visible")).toBool());
	QVERIFY(!context->hasVariable(QStringLiteral("search.highlight")));
	QVERIFY(!document.leftPanel()->isShowingSearchResults());

	// Ctrl+F переключает ту же строку в режим поиска: панель заполняется
	// найденным, подсветка снимается.
	document.leftPanel()->tree()->setFocus(Qt::OtherFocusReason);
	QTest::keyClick(&document, Qt::Key_F, Qt::ControlModifier);
	QVERIFY(bar->isVisible());
	QTRY_VERIFY_WITH_TIMEOUT(document.leftPanel()->isShowingSearchResults(), 5000);
	QCOMPARE(document.leftPanel()->highlightedCount(), 0);
	QVERIFY(context->variable(QStringLiteral("search.visible")).toBool());
	QVERIFY(!context->variable(QStringLiteral("highlight.visible")).toBool());

	// Адрес `search://...` в адресной строке применяется как поиск вместе
	// со всеми параметрами, а строка поиска получает запрос.
	DirectorySearchAddress search;
	search.root = DirectoryAddress::fromLocalPath(temporary.path());
	search.query.text = QStringLiteral(".txt");
	search.query.byName = false;
	search.query.byContents = true;
	search.query.pattern = DirectorySearchPattern::Regex;
	search.query.caseSensitive = true;
	search.query.recursive = true;
	search.query.byFiles = false;

	auto* crumbs = document.leftPanel()->breadCrumbs();
	crumbs->startEditing();
	crumbs->lineEdit()->setText(search.toString());
	QTest::keyClick(crumbs->lineEdit(), Qt::Key_Return);
	// Результаты прежнего поиска ещё видны: ждём, пока параметры нового
	// адреса доедут до контекста.
	QTRY_VERIFY_WITH_TIMEOUT(!context->variable(QStringLiteral("search.byName")).toBool(),
		5000);
	QVERIFY(document.leftPanel()->isShowingSearchResults());
	QCOMPARE(bar->input()->text(), QStringLiteral(".txt"));
	QVERIFY(context->variable(QStringLiteral("search.byContents")).toBool());
	QCOMPARE(context->variable(QStringLiteral("search.pattern")).toString(),
		QStringLiteral("regex"));
	QVERIFY(!context->variable(QStringLiteral("search.files")).toBool());
	QVERIFY(context->variable(QStringLiteral("search.dirs")).toBool());
	QVERIFY(!context->hasVariable(QStringLiteral("search.highlight")));

	// «Назад» снимает результаты, «Вперёд» возвращает параметры поиска.
	QVERIFY(document.leftPanel()->goBack());
	QVERIFY(!document.leftPanel()->isShowingSearchResults());
	{
		const QSignalBlocker block(bar->input());
		bar->input()->setText(QStringLiteral("zzz"));
	}
	QVERIFY(document.leftPanel()->goForward());
	QTRY_VERIFY_WITH_TIMEOUT(document.leftPanel()->isShowingSearchResults(), 5000);
	QCOMPARE(bar->input()->text(), QStringLiteral(".txt"));

	// Крошки в результатах показывают обычный путь каталога, а источник —
	// `search` (никаких `search:имя` в адресной строке).
	QCOMPARE(crumbs->sourceName(), QStringLiteral("search"));
	QCOMPARE(crumbs->address().toString(),
		DirectoryAddress::fromLocalPath(temporary.path()).toString());

	// F4 в результатах: режим правки открывается без исключений, поле — путь,
	// комбо — источник search.
	crumbs->startEditing();
	QVERIFY(crumbs->isEditing());
	auto* scheme = crumbs->findChild<QComboBox*>(QStringLiteral("BreadCrumbsScheme"));
	QVERIFY(scheme);
	QCOMPARE(scheme->currentText(), QStringLiteral("search"));
	QVERIFY(crumbs->lineEdit()->text().startsWith(
		DirectoryAddress::fromLocalPath(temporary.path()).nativePath()));
	QVERIFY(crumbs->lineEdit()->text().contains(QStringLiteral("?pattern=.txt")));

	// Смена источника не выключает режим правки.
	const int fileIndex = scheme->findText(QStringLiteral("file"));
	QVERIFY(fileIndex >= 0);
	scheme->setCurrentIndex(fileIndex);
	QVERIFY(crumbs->isEditing());

	// Путь с источником search применяет поиск от этого каталога.
	scheme->setCurrentIndex(scheme->findText(QStringLiteral("search")));
	crumbs->lineEdit()->setText(
		DirectoryAddress::fromLocalPath(temporary.path()).nativePath());
	QTest::keyClick(crumbs->lineEdit(), Qt::Key_Return);
	QVERIFY(!crumbs->isEditing());
	QVERIFY(document.leftPanel()->isShowingSearchResults());

	// Escape закрывает поиск и снимает подсветку.
	QTest::keyClick(bar->input(), Qt::Key_Escape);
	QVERIFY(!bar->isVisible());
	QCOMPARE(document.leftPanel()->highlightedCount(), 0);
	QVERIFY(document.leftPanel()->tree()->highlightedIds().isEmpty());
}

void TestDirectoryExplorer::testExplorerHighlightIncludesDirectories() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("sub")));
	for (const auto& name : { QStringLiteral("sub.txt"), QStringLiteral("other.txt") }) {
		QFile file(root.filePath(name));
		QVERIFY(file.open(QIODevice::WriteOnly));
		QVERIFY(file.write("text") > 0);
		file.close();
	}

	DirectoryExplorerService service;
	SingleExplorerDocument document(&service);
	auto global = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("."));
	auto context = std::make_shared<CommandContext>(nullptr, global, QStringLiteral("doc"));
	document.setContext(context);
	document.resize(900, 600);
	document.show();
	QTest::qWait(50);
	QVERIFY(document.navigate(0,
		DirectoryAddress::fromLocalPath(temporary.path()).toString()));

	auto* panel = document.mainPanel();
	QVERIFY(panel);
	auto* bar = document.findChild<SearchBar*>();
	QVERIFY(bar);

	// Подсветка по имени находит и файл, и каталог: папка с подходящим
	// именем — такой же элемент уровня, как файл.
	panel->tree()->setFocus(Qt::OtherFocusReason);
	QTest::keyClick(panel->tree(), Qt::Key_S, Qt::AltModifier);
	QVERIFY(bar->isVisible());
	bar->input()->setText(QStringLiteral("sub"));

	QTRY_COMPARE_WITH_TIMEOUT(panel->highlightedCount(), 2, 5000);

	const auto directoryId = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("sub"))).toString();
	const auto fileId = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("sub.txt"))).toString();
	QVERIFY(panel->tree()->highlightedIds().contains(directoryId));
	QVERIFY(panel->tree()->highlightedIds().contains(fileId));

	// Подсветка каталога видна так же, как у файла: у строки задан фон.
	auto* model = static_cast<DrillDownTreeModel*>(panel->tree()->model());
	QVERIFY(model);
	bool directoryHighlighted = false;
	bool fileHighlighted = false;
	for (int row = 0; row < model->rowCount(); row++) {
		const auto node = model->nodeAt(row);
		if (!node) {
			continue;
		}

		const bool highlighted = model->item(row, 0)
			->data(Qt::BackgroundRole).isValid();
		if (node->name() == QStringLiteral("sub")) {
			directoryHighlighted = highlighted;
		}
		else if (node->name() == QStringLiteral("sub.txt")) {
			fileHighlighted = highlighted;
		}
	}
	QVERIFY2(directoryHighlighted, "каталог должен подсвечиваться как файл");
	QVERIFY(fileHighlighted);
}

void TestDirectoryExplorer::testDirectoryOperation() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("source")));
	QVERIFY(root.mkdir(QStringLiteral("target")));

	QFile source(root.filePath(QStringLiteral("source/data.txt")));
	QVERIFY(source.open(QIODevice::WriteOnly));
	source.write("payload");
	source.close();

	DirectoryExplorerService service;
	BackgroundTaskRegistry registry;
	DirectoryOperation operation(&service, &registry);
	QSignalSpy finished(&operation, &DirectoryOperation::finished);
	QSignalSpy progressed(&operation, &DirectoryOperation::progressed);

	const auto sourceAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("source/data.txt")));
	const auto targetAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("target")));

	// Копирование идёт через реестр: задача видна, прогресс обновляется.
	const auto copyId = operation.start(DirectoryOperation::Kind::Copy,
		{ sourceAddress }, targetAddress, false);
	QVERIFY(!copyId.isEmpty());
	QVERIFY(registry.hasTask(copyId));
	QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
	QCOMPARE(finished.at(0).at(0).toBool(), true);
	QCOMPARE(finished.at(0).at(2).toInt(), 1);
	QVERIFY(!registry.hasTask(copyId));
	QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("target/data.txt"))));
	QVERIFY(progressed.count() >= 1);

	// Отмена до начала: операция завершается без обработки элементов.
	const auto cancelId = operation.start(DirectoryOperation::Kind::Copy,
		{ sourceAddress }, targetAddress, true);
	QVERIFY(!cancelId.isEmpty());
	registry.requestCancel(cancelId);
	QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 2, 5000);
	QCOMPARE(finished.at(1).at(1).toBool(), true);
	QCOMPARE(finished.at(1).at(2).toInt(), 0);
	QVERIFY(!registry.hasTask(cancelId));

	// Удаление по умолчанию — в корзину: файл исчезает из каталога.
	const auto copyAddress = DirectoryAddress::fromLocalPath(
		root.filePath(QStringLiteral("target/data.txt")));
	const auto removeId = operation.start(DirectoryOperation::Kind::Remove,
		{ copyAddress }, DirectoryAddress(), false);
	QVERIFY(!removeId.isEmpty());
	QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 3, 5000);
	QCOMPARE(finished.at(2).at(0).toBool(), true);
	QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("target/data.txt"))));
}

void TestDirectoryExplorer::testAddressEditingScheme() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	DirectoryExplorerService service;
	DualExplorerPanel panel(&service);
	QVERIFY(panel.navigateTo(DirectoryAddress::fromLocalPath(temporary.path())));

	panel.breadCrumbs()->startEditing();
	QVERIFY(panel.breadCrumbs()->isEditing());

	auto* scheme = panel.breadCrumbs()->findChild<QComboBox*>(
		QStringLiteral("BreadCrumbsScheme"));
	QVERIFY(scheme);
	QVERIFY(scheme->count() >= 1);
	QCOMPARE(scheme->currentText(), QStringLiteral("file"));

	// Схема в поле не пишется: она в комбобоксе, а в поле — путь как есть.
	const auto address = DirectoryAddress::fromLocalPath(temporary.path());
	QCOMPARE(panel.breadCrumbs()->lineEdit()->text(), address.nativePath());

	// Смена типа не портит введённый адрес: путь остаётся прежним.
	const int zipIndex = scheme->findText(QStringLiteral("zip"));
	QVERIFY(zipIndex >= 0);
	scheme->setCurrentIndex(zipIndex);
	QCOMPARE(panel.breadCrumbs()->lineEdit()->text(), address.nativePath());

	const int fileIndex = scheme->findText(QStringLiteral("file"));
	QVERIFY(fileIndex >= 0);
	scheme->setCurrentIndex(fileIndex);
	QCOMPARE(panel.breadCrumbs()->lineEdit()->text(), address.nativePath());

	// Полный адрес с префиксом подсистемы распознаётся: подсистема в комбо,
	// а в поле остаётся только путь внутри неё.
	panel.breadCrumbs()->startEditing();
	panel.breadCrumbs()->lineEdit()->setText(QStringLiteral("zip://")
		+ address.nativePath());
	QTest::keyClick(panel.breadCrumbs()->lineEdit(), Qt::Key_Return);
	QCOMPARE(scheme->currentText(), QStringLiteral("zip"));
	QCOMPARE(panel.breadCrumbs()->lineEdit()->text(), address.nativePath());

	// Потеря фокуса не завершает правку: можно уйти в комбобокс, выбрать
	// источник и вернуться к вводу адреса.
	panel.focusTree();
	QTest::qWait(10);
	QVERIFY(panel.breadCrumbs()->isEditing());
	scheme->setCurrentIndex(scheme->findText(QStringLiteral("lan")));
	QTest::qWait(10);
	QVERIFY(panel.breadCrumbs()->isEditing());

	// Выход — только Enter, галочка «применить адрес» или Escape.
	auto* applyButton = panel.breadCrumbs()->findChild<QToolButton*>(
		QStringLiteral("BreadCrumbsEditButton"));
	QVERIFY(applyButton);
	panel.breadCrumbs()->lineEdit()->setText(address.nativePath());
	scheme->setCurrentIndex(scheme->findText(QStringLiteral("file")));
	applyButton->click();
	QVERIFY(!panel.breadCrumbs()->isEditing());
	QCOMPARE(panel.currentAddress().scheme(), DirectoryAddress::Scheme::File);

	// Возвращаемся к файловой подсистеме: адрес снова становится каталогом.
	scheme->setCurrentIndex(scheme->findText(QStringLiteral("file")));
	panel.breadCrumbs()->lineEdit()->setText(address.nativePath());

	// После применения адреса режим правки закрывается.
	QTest::keyClick(panel.breadCrumbs()->lineEdit(), Qt::Key_Return);
	QVERIFY(!panel.breadCrumbs()->isEditing());
	QCOMPARE(panel.currentAddress().scheme(), DirectoryAddress::Scheme::File);
}

void TestDirectoryExplorer::testBreadcrumbChildrenPicker() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	QDir root(temporary.path());
	QVERIFY(root.mkdir(QStringLiteral("sub")));

	DirectoryExplorerService service;
	DualExplorerPanel panel(&service);
	QVERIFY(panel.navigateTo(DirectoryAddress::fromLocalPath(temporary.path())));

	// У последнего элемента пути есть значок выбора: он открывает список
	// подкаталогов, и одним щелчком панель входит внутрь.
	auto* picker = panel.breadCrumbs()->findChild<QToolButton*>(
		QStringLiteral("BreadCrumbPicker"));
	QVERIFY(picker);
	// Кнопка видна сразу после последнего каталога пути, а не только его метки.
	panel.resize(700, 400);
	panel.show();
	QTest::qWait(30);
	QVERIFY(picker->isVisible());


	QVERIFY(picker->width() > 0);
	const QRect pickerRect(picker->mapTo(&panel, QPoint(0, 0)), picker->size());
	QVERIFY(panel.rect().contains(pickerRect));
	QVERIFY2(picker->geometry().left() > 0, "кнопка выбора стоит после пути");
	QVERIFY(picker->menu());
	emit picker->menu()->aboutToShow();
	const auto actions = picker->menu()->actions();
	QVERIFY(!actions.isEmpty());
	QVERIFY(actions.first()->text().contains(QStringLiteral("sub")));
	actions.first()->trigger();
	QCOMPARE(panel.currentAddress().fileName(), QStringLiteral("sub"));

	// В результатах поиска кнопка выбора тоже есть: она открывает подкаталоги
	// каталога, откуда начался поиск, и снимает результаты.
	DirectorySearchAddress search;
	search.root = DirectoryAddress::fromLocalPath(temporary.path());
	search.query.text = QStringLiteral("sub");
	search.query.recursive = true;

	QString error;
	DirectorySearchService searchService(&service);
	const auto found = searchService.search(search.root, search.query, {}, error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QVERIFY(panel.showSearchResults(search, found));
	QVERIFY(panel.isShowingSearchResults());

	const auto pickers = panel.breadCrumbs()->findChildren<QToolButton*>(
		QStringLiteral("BreadCrumbPicker"));
	QVERIFY(!pickers.isEmpty());
	auto* searchPicker = pickers.last();
	QVERIFY(searchPicker->menu());
	emit searchPicker->menu()->aboutToShow();
	const auto searchActions = searchPicker->menu()->actions();
	QVERIFY(!searchActions.isEmpty());

	QAction* subAction = nullptr;
	for (auto* action : searchActions) {
		if (action->text().contains(QStringLiteral("sub"))) {
			subAction = action;
		}
	}
	QStringList menuTexts;
	for (auto* action : searchActions) {
		menuTexts << QStringLiteral("%1 (%2)").arg(action->text()).arg(action->isEnabled() ? 1 : 0);
	}
	QVERIFY2(subAction, "в меню нет подкаталога поиска");
	subAction->trigger();
	QVERIFY(!panel.isShowingSearchResults());
	QCOMPARE(panel.currentAddress().fileName(), QStringLiteral("sub"));

	// Короткий путь: кнопка выбора видна и в адресной строке реального
	// каталога, а не только в длинном временном пути.
	const auto drive = DirectoryAddress::parse(QStringLiteral("C:/"));
	QVERIFY(drive.has_value());
	QVERIFY(panel.navigateTo(*drive));
	QTest::qWait(10);
	const auto shortPickers = panel.breadCrumbs()->findChildren<QToolButton*>(
		QStringLiteral("BreadCrumbPicker"));
	QVERIFY(!shortPickers.isEmpty());
	QVERIFY(shortPickers.last()->isVisible());
}

void TestDirectoryExplorer::testBackgroundTasksPanel() {
	BackgroundTaskRegistry registry;
	registry.beginTask(QStringLiteral("copy"), QStringLiteral("Копирование"),
		true, true);
	registry.setTaskProgress(QStringLiteral("copy"), 30);

	BackgroundTasksPanel panel(&registry);
	auto* progress = panel.findChild<QProgressBar*>(
		QStringLiteral("BackgroundTaskProgress"));
	QVERIFY(progress);
	QCOMPARE(progress->value(), 30);

	// Пауза и отмена передают намерение пользователя в реестр.
	auto* pause = panel.findChild<QToolButton*>(QStringLiteral("BackgroundTaskPause"));
	QVERIFY(pause);
	pause->click();
	QVERIFY(registry.isPaused(QStringLiteral("copy")));
	QTest::qWait(10);

	auto* cancel = panel.findChild<QToolButton*>(QStringLiteral("BackgroundTaskCancel"));
	QVERIFY(cancel);
	cancel->click();
	QVERIFY(registry.isCancelRequested(QStringLiteral("copy")));

	// Без права на управление кнопок нет.
	registry.endTask(QStringLiteral("copy"));
	// Строки пересобираются через deleteLater: нужен оборот цикла событий.
	QTest::qWait(10);
	registry.beginTask(QStringLiteral("plain"), QStringLiteral("Без управления"));
	QVERIFY(!panel.findChild<QToolButton*>(QStringLiteral("BackgroundTaskPause")));
	QVERIFY(!panel.findChild<QToolButton*>(QStringLiteral("BackgroundTaskCancel")));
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
		return triggerNodeMenuAction(tree, text, &menuActions);
	};

	QVERIFY(triggerAction(QStringLiteral("Копировать путь")));
	QVERIFY(menuActions.contains(QStringLiteral("Редактировать (F4)")));
	QVERIFY(!menuActions.contains(QStringLiteral("Просмотр (F3)")));
	QVERIFY(menuActions.contains(QStringLiteral("Копировать в другую панель (F5)")));
	QVERIFY(menuActions.contains(QStringLiteral("Переименовать (F2)")));
	QVERIFY(menuActions.contains(QStringLiteral("Удалить (F8)")));
	QVERIFY2(menuActions.contains(QStringLiteral("Копировать имя файла")),
		qPrintable(menuActions.join(QStringLiteral(" | "))));
	QVERIFY2(menuActions.contains(QStringLiteral("Вырезать (Ctrl+X)")),
		qPrintable(menuActions.join(QStringLiteral(" | "))));
	QVERIFY(menuActions.contains(QStringLiteral("Свойства")));

	auto* clipboard = QGuiApplication::clipboard();
	QVERIFY(clipboard);
	QVERIFY(clipboard->text().contains(QStringLiteral("file.txt")));

	QVERIFY(triggerAction(QStringLiteral("Копировать в буфер обмена (Shift+F5)")));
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

	// Параметры поиска и подсветки объявлены в контексте сразу, обе группы
	// по умолчанию ищут файлы и каталоги.
	QVERIFY(context->variable(QStringLiteral("search.files")).toBool());
	QVERIFY(context->variable(QStringLiteral("search.dirs")).toBool());
	QVERIFY(context->variable(QStringLiteral("highlight.files")).toBool());
	QVERIFY(context->variable(QStringLiteral("highlight.dirs")).toBool());
	QVERIFY(!context->variable(QStringLiteral("search.visible")).toBool());
	QVERIFY(!context->variable(QStringLiteral("highlight.visible")).toBool());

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
