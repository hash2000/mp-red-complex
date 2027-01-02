#include <QtTest/QtTest>
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown.h"
#include "Libs/Feed/formats/feed_card_format.h"
#include "Libs/Feed/formats/markdown/markdown_card_format.h"
#include "Libs/Feed/feed/feed_card_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_code_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_list_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_table_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_image_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_sticker_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_video_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_file_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_attachment_group_widget.h"
#include "Libs/Feed/feed/feed_entry_widget.h"
#include "Libs/Feed/feed/feed_view.h"
#include "Libs/Feed/model/feed_model.h"
#include "Libs/Feed/storage/feed_storage.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QPushButton>
#include <QFile>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QImage>
#include <QSet>
#include <QTest>
#include <QTreeWidget>
#include <QWheelEvent>
#include <QtDebug>

#include <algorithm>
#include <memory>

namespace {

/// Хранилище в памяти: журнал записей, который отдаёт их страницами так же,
/// как база — от новых к старым.
class MemoryFeedStorage final : public Feed::IFeedStorage {
public:
	explicit MemoryFeedStorage(int size = 0) {
		for (int index = 0; index < size; index++) {
			Feed::Entry entry;
			entry.id = QStringLiteral("e%1").arg(index + 1);
			entry.sequence = index + 1;
			messages.append(entry);
		}
	}

	QString historyId() const override {
		return QStringLiteral("memory");
	}

	QVector<Feed::Entry> load(const Feed::Request& request) override {
		++loadCalls;
		lastLimit = request.limit;
		QVector<Feed::Entry> result;
		for (int index = messages.size() - 1; index >= 0; index--) {
			const auto& entry = messages.at(index);
			// Якорь 0 при `Older` — самые новые записи журнала.
			if (request.anchorSequence > 0
				&& entry.sequence >= request.anchorSequence) {
				continue;
			}
			result.append(entry);
			if (result.size() >= request.limit) {
				break;
			}
		}
		std::reverse(result.begin(), result.end());
		return result;
	}

	int loadCalls = 0;
	int lastLimit = 0;
	QVector<Feed::Entry> messages;
};

/// Запись с одной карточкой, чтобы лента сразу получила минимальное
/// содержимое и смогла посчитать высоту.
Feed::Entry makeEntry(const QString& id, qint64 sequence,
	const QString& text = QStringLiteral("текст")) {
	Feed::Entry entry;
	entry.id = id;
	entry.sequence = sequence;

	Markdown::TextBlock textBlock;
	Markdown::Paragraph paragraph;
	Markdown::TextRun run;
	run.text = text;
	paragraph.runs.append(run);
	textBlock.paragraphs.append(paragraph);
	Markdown::Block content;
	content.content = textBlock;

	Feed::Card card;
	card.id = id + QStringLiteral("#card");
	card.title = QStringLiteral("автор");
	card.subtitle = QStringLiteral("12:00");
	card.titleInline = true;
	card.blocks.append(content);
	entry.cards.append(card);
	return entry;
}

/// Запись с блоком кода: колесо над кодом должно достаться ленте.
Feed::Entry makeCodeEntry(const QString& id, qint64 sequence) {
	Feed::Entry entry;
	entry.id = id;
	entry.sequence = sequence;

	Markdown::CodeBlock code;
	code.language = QStringLiteral("cpp");
	QStringList lines;
	for (int index = 0; index < 12; index++) {
		lines.append(QStringLiteral("int value%1 = %1;").arg(index));
	}
	code.text = lines.join(QLatin1Char('\n'));

	Markdown::Block content;
	content.content = code;

	Feed::Card card;
	card.id = id + QStringLiteral("#card");
	card.blocks.append(content);
	entry.cards.append(card);
	return entry;
}

} // namespace

class TestFeed : public QObject {
	Q_OBJECT

private slots:
	void reloadLoadsNewestPage();
	void loadOlderPrependsHistory();
	void depthLimitDropsOldest();
	void appendKeepsOrder();
	void updateAndRemoveEntries();
	void storageReceivesRequestedLimit();
	void blockSpacingAndPaddingApplied();
	void viewAlignsToBottom();
	void viewRequestsOlderOnlyOnReachStart();
	void cardCalculatesHeightFromContent();
	void listBlockPaintsWithinCard();
	void listBlockIsDrawn();
	void cardBlocksStackVertically();
	void themeLoadsFromFile();
	void tableCellsAreNotFocusable();
	void cardCopiesMarkdownWithoutHeader();
	void cardSelectsAndCopiesText();
	void tableBlockSelectsRowsAsMarkdown();
	void listBlockSelectsEntriesAsMarkdown();
	void listBlockKeepsCheckboxAndArrowWorking();
	void cardSelectsTableHeaderAcrossGesture();
	void cardSelectsTableAcrossGesture();
	void codeBlockHeightFitsItsLines();
	void codeBlockIsFrozen();
	void codeBlockTakesPartInCardSelection();
	void cardSelectsCodeByMouseDrag();
	void feedScrollsOverFrozenCode();
	void cardUsesCustomDataFormat();
	void imageBlockUsesMediaProviderBytes();
	void jpegAndPngSupportedByImageBlock();
	void videoBlockOpensOnlyOnRequest();
	void fileBlockOpensOnlyOnRequest();
	void attachmentGroupRendersMosaicAndFiles();
	void stickerBlockUsesThemeSizeAndDrawsImage();
};

void TestFeed::reloadLoadsNewestPage() {
	// Given: журнал на 250 записей и страница по 100.
	auto storage = std::make_unique<MemoryFeedStorage>(250);
	auto* raw = storage.get();
	Feed::Model model;
	Feed::Options options;
	options.pageSize = 100;
	options.maxDepth = 1000;
	model.setStorage(std::move(storage));
	model.setOptions(options);

	// When: лента открывается.
	QSignalSpy spy(&model, &Feed::Model::reset);
	model.reload();

	// Then: пришла самая свежая страница, история уходит глубже.
	QCOMPARE(spy.count(), 1);
	QCOMPARE(model.count(), 100);
	QCOMPARE(model.entries().last().id, QStringLiteral("e250"));
	QCOMPARE(model.entries().first().id, QStringLiteral("e151"));
	QVERIFY(model.hasOlder());
	QVERIFY(raw->loadCalls >= 1);
}

void TestFeed::updateAndRemoveEntries() {
	Feed::Model model;
	model.setStorage(std::make_unique<MemoryFeedStorage>(5));
	model.reload();
	QCOMPARE(model.count(), 5);

	QSignalSpy updatedSpy(&model, &Feed::Model::updated);
	QSignalSpy removedSpy(&model, &Feed::Model::removed);

	Feed::Entry replacement = makeEntry(QStringLiteral("e3"), 999);
	replacement.data = QStringLiteral("changed");
	QVERIFY(model.update(replacement));
	QCOMPARE(updatedSpy.count(), 1);
	QCOMPARE(model.count(), 5);
	QCOMPARE(model.entries().at(2).data.toString(), QStringLiteral("changed"));
	// Порядковый номер сохраняется, даже если запись пришла с другим sequence.
	QCOMPARE(model.entries().at(2).sequence, qint64(3));
	QVERIFY(!model.update(makeEntry(QStringLiteral("missing"), 1)));
	QCOMPARE(updatedSpy.count(), 1);

	QVERIFY(model.remove(QStringLiteral("e2")));
	QCOMPARE(removedSpy.count(), 1);
	QCOMPARE(model.count(), 4);
	QVERIFY(!model.contains(QStringLiteral("e2")));
	QCOMPARE(model.entries().at(1).id, QStringLiteral("e3"));
	QVERIFY(!model.remove(QStringLiteral("e2")));
	QCOMPARE(removedSpy.count(), 1);
}

void TestFeed::loadOlderPrependsHistory() {
	// Given: открытая лента с первой страницей.
	Feed::Model model;
	Feed::Options options;
	options.pageSize = 50;
	options.maxDepth = 1000;
	model.setStorage(std::make_unique<MemoryFeedStorage>(120));
	model.setOptions(options);
	model.reload();
	QCOMPARE(model.count(), 50);

	// When: пользователь прокрутил вглубь истории.
	QSignalSpy older(&model, &Feed::Model::olderLoaded);
	QVERIFY(model.loadOlder());

	// Then: старые записи встали перед новыми.
	QCOMPARE(older.count(), 1);
	QCOMPARE(older.first().first().toInt(), 50);
	QCOMPARE(model.count(), 100);
	QCOMPARE(model.entries().last().id, QStringLiteral("e120"));
	QCOMPARE(model.entries().first().id, QStringLiteral("e21"));
}

void TestFeed::depthLimitDropsOldest() {
	// Given: глубина ограничена 60 записями, страница — 40.
	Feed::Model model;
	Feed::Options options;
	options.pageSize = 40;
	options.maxDepth = 60;
	model.setStorage(std::make_unique<MemoryFeedStorage>(200));
	model.setOptions(options);
	model.reload();
	QCOMPARE(model.count(), 40);

	// When: подгружаем страницы, пока не упрёмся в предел глубины.
	QVERIFY(model.loadOlder());

	// Второй раз глубина уже исчерпана: больше некуда.
	QVERIFY(!model.loadOlder());

	// Then: в модели ровно `maxDepth` последних записей, старые отброшены.
	QCOMPARE(model.count(), 60);
	QCOMPARE(model.entries().last().id, QStringLiteral("e200"));
	QCOMPARE(model.entries().first().id, QStringLiteral("e141"));
	QVERIFY(!model.hasOlder());
}

void TestFeed::appendKeepsOrder() {
	// Given: загруженная история.
	Feed::Model model;
	model.setStorage(std::make_unique<MemoryFeedStorage>(3));
	model.reload();
	const qint64 newest = model.entries().last().sequence;

	// When: пришла новая запись.
	QSignalSpy spy(&model, &Feed::Model::appended);
	QVERIFY(model.append(makeEntry(QStringLiteral("fresh"), 1)));

	// Then: она встала в конец с возрастающим номером, повтор не принят.
	QCOMPARE(spy.count(), 1);
	QCOMPARE(model.count(), 4);
	QCOMPARE(model.entries().last().id, QStringLiteral("fresh"));
	QVERIFY(model.entries().last().sequence > newest);
	QVERIFY(!model.append(makeEntry(QStringLiteral("fresh"), 99)));
}

void TestFeed::storageReceivesRequestedLimit() {
	// Given: страница по 25, глубина 1000.
	auto storage = std::make_unique<MemoryFeedStorage>(100);
	auto* raw = storage.get();
	Feed::Model model;
	Feed::Options options;
	options.pageSize = 25;
	options.maxDepth = 1000;
	model.setStorage(std::move(storage));
	model.setOptions(options);

	// When: открываем ленту и листаем вглубь.
	model.reload();
	QCOMPARE(raw->lastLimit, 25);
	QVERIFY(model.loadOlder());

	// Then: запрос ушёл с полной страницей, а не с пределом истории.
	QCOMPARE(raw->lastLimit, 25);
}

void TestFeed::blockSpacingAndPaddingApplied() {
	// Given: карточка со своим стилем.
	Feed::Card card;
	card.id = QStringLiteral("card");
	card.title = QStringLiteral("автор");
	card.subtitle = QStringLiteral("12:00");
	card.titleInline = true;
	card.style.padding = QMargins(14, 10, 14, 10);
	card.style.radius = 8;

	Feed::BlockContext context;
	Feed::CardWidget widget(card, context);
	widget.resize(240, widget.heightForWidth(240));

	// Then: высота учитывает отступы содержимого, а не равна нулю.
	QVERIFY(widget.heightForWidth(240) > 20);
	QVERIFY(widget.contentRect().top() >= 10);
}

void TestFeed::viewAlignsToBottom() {
	// Given: пустая лента с выравниванием по низу (как в чате).
	Feed::View view;
	view.resize(400, 300);
	view.setContentAlignment(Qt::AlignBottom);
	view.setEntries({ makeEntry(QStringLiteral("e1"), 1) });
	view.show();

	// Then: единственная запись прижата к низу области.
	QVERIFY(view.isAtEnd());
	QVERIFY(!view.isPinnedToEnd() || view.isAtEnd());
	QVERIFY(view.contentHeight() > 0);
}

void TestFeed::viewRequestsOlderOnlyOnReachStart() {
	// Given: лента, подключённая к модели с одной страницей.
	Feed::Model model;
	Feed::Options options;
	options.pageSize = 20;
	model.setStorage(std::make_unique<MemoryFeedStorage>(100));
	model.setOptions(options);
	model.reload();

	Feed::View view;
	view.resize(400, 300);
	view.setEntries(model.entries());
	view.show();

	// Then: пока пользователь не дошёл до начала, подгрузка не запрашивается.
	QSignalSpy spy(&view, &Feed::View::reachedStart);
	QCoreApplication::processEvents();
	QCOMPARE(spy.count(), 0);
	QCOMPARE(model.count(), 20);
}

void TestFeed::cardCalculatesHeightFromContent() {
	// Given: пустая карточка и карточка с длинным текстом.
	Feed::BlockContext context;
	Feed::Card empty;
	empty.id = QStringLiteral("empty");
	empty.blocks.clear();
	empty.title.clear();
	empty.subtitle.clear();

	Feed::CardWidget emptyWidget(empty, context);
	Feed::CardWidget textWidget(makeEntry(QStringLiteral("t"), 1,
		QStringLiteral("длинный текст, который должен переноситься по словам "
			"и занимать несколько строк при узкой ширине")).cards.first(),
		context);

	// Then: карточка без содержимого ниже карточки с текстом, и высота растёт
	// при сужении.
	const int wide = textWidget.heightForWidth(400);
	const int narrow = textWidget.heightForWidth(120);
	QVERIFY(wide > 0);
	QVERIFY(narrow > wide);
}

void TestFeed::themeLoadsFromFile() {
	// Given: файл темы ленты.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString path = dir.filePath(QStringLiteral("feed.yaml"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
	file.write("feed:\n"
		"  colors:\n"
		"    text: \"#112233\"\n"
		"    accent: \"#445566\"\n"
		"  metrics:\n"
		"    cardSpacing: 12\n");
	file.close();

	// When: тему читает лента.
	const Feed::Theme theme = Feed::Theme::loadFromFile(path);

	// Then: цвета и отступ взяты из файла.
	QCOMPARE(theme.text, QColor(0x11, 0x22, 0x33));
	QCOMPARE(theme.accent, QColor(0x44, 0x55, 0x66));
	QCOMPARE(theme.cardSpacing, 12);
}

void TestFeed::listBlockPaintsWithinCard() {
	// Given: вложенный список в карточке.
	Feed::BlockContext context;
	Feed::Card card;
	card.id = QStringLiteral("list");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral("- 1\n- 2\n  - 2 1"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);
	// Скрытому виджету Qt откладывает resize до показа: раскладка блока
	// применяется только после show().
	widget.show();
	QCoreApplication::processEvents();

	// Then: дерево получило все пункты и вложенность.
	auto* tree = widget.findChild<QTreeWidget*>();
	QVERIFY(tree != nullptr);
	QCOMPARE(tree->topLevelItemCount(), 2);
	// Вложенный пункт принадлежит последнему пункту верхнего уровня.
	QCOMPARE(tree->topLevelItem(1)->childCount(), 1);
	QVERIFY(tree->topLevelItem(1)->isExpanded());

	// Then: высота блока вмещает три пункта, а не одну строку.
	QVERIFY(tree->height() >= 3 * tree->fontMetrics().height());
	// Блок занимает всю ширину содержимого и не выходит за карточку.
	QCOMPARE(tree->width(), widget.contentRect().width());
	QVERIFY(tree->geometry().bottom() <= widget.height());
}

void TestFeed::listBlockIsDrawn() {
	// Given: карточка со списком и прозрачным фоном.
	Feed::BlockContext context;
	Feed::Card card;
	card.id = QStringLiteral("draw");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral("- маркер один\n- маркер два"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);

	QImage image(widget.size(), QImage::Format_ARGB32);
	image.fill(Qt::transparent);
	widget.render(&image);

	// Then: в области списка есть нарисованные пиксели. Раньше блок получал
	// нулевую высоту и дерево не рисовало ничего.
	auto* tree = widget.findChild<QTreeWidget*>();
	QVERIFY(tree != nullptr);
	const QRect area = tree->geometry();
	int painted = 0;
	for (int y = area.top(); y <= area.bottom() && y < image.height(); y++) {
		for (int x = area.left(); x <= area.right() && x < image.width(); x++) {
			if (qAlpha(image.pixel(x, y)) > 0) {
				painted++;
			}
		}
	}
	QVERIFY2(painted > 20, qPrintable(QStringLiteral("нарисовано %1 пикселей")
		.arg(painted)));
}

void TestFeed::cardBlocksStackVertically() {
	// Given: карточка из текста и списка.
	Feed::BlockContext context;
	Feed::Card card;
	card.id = QStringLiteral("mixed");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(
		QStringLiteral("первый абзац\n\n- пункт\n- ещё пункт"));

	Feed::CardWidget widget(card, context);
	const int height = widget.heightForWidth(280);
	widget.resize(280, height);
	widget.placeParts(280);

	// Then: блоки идут друг под другом без наложений и все влезают.
	QVector<QRect> rects;
	for (auto* child : widget.findChildren<Feed::BlockWidget*>()) {
		rects.append(child->geometry());
	}
	QVERIFY(rects.size() >= 2);
	std::sort(rects.begin(), rects.end(),
		[](const QRect& left, const QRect& right) {
			return left.top() < right.top();
		});
	for (int index = 0; index < rects.size(); index++) {
		QVERIFY(rects.at(index).height() > 0);
		QVERIFY(rects.at(index).bottom() <= widget.height());
		if (index > 0) {
			QVERIFY(rects.at(index).top() > rects.at(index - 1).top());
		}
	}
}

void TestFeed::tableCellsAreNotFocusable() {
	// Given: карточка с таблицей.
	Feed::BlockContext context;
	Feed::Card card;
	card.id = QStringLiteral("table");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral(
		"| a | b |\n|---|---|\n| 1 | 2 |"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);

	// Then: таблица как дерево в панелях: линии есть, заливки и курсора нет.
	auto* table = widget.findChild<QTableWidget*>();
	QVERIFY(table != nullptr);
	QCOMPARE(table->selectionMode(), QAbstractItemView::NoSelection);
	QCOMPARE(table->focusPolicy(), Qt::NoFocus);
	QVERIFY(table->showGrid());
	QVERIFY(table->styleSheet().contains(QStringLiteral("transparent")));
	for (int row = 0; row < table->rowCount(); row++) {
		for (int column = 0; column < table->columnCount(); column++) {
			QVERIFY(!(table->item(row, column)->flags()
				& Qt::ItemIsSelectable));
		}
	}
}

void TestFeed::cardCopiesMarkdownWithoutHeader() {
	// Given: карточка с шапкой и текстом с начертанием.
	Feed::MarkdownCardFormat markdownFormat;
	Feed::BlockContext context;
	context.format = &markdownFormat;
	Feed::Card card;
	card.id = QStringLiteral("copy");
	card.title = QStringLiteral("автор");
	card.subtitle = QStringLiteral("12:00");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral("привет **мир**"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);

	// Then: без выделения копируется содержимое в markdown, без шапки.
	QVERIFY(!widget.hasSelectedText());
	QCOMPARE(widget.markdownText(), QStringLiteral("привет **мир**"));

	widget.copyToClipboard();
	QCOMPARE(QApplication::clipboard()->text(), widget.markdownText());
	QVERIFY(!QApplication::clipboard()->text().contains("автор"));
}

void TestFeed::cardSelectsAndCopiesText() {
	// Given: карточка из двух текстовых абзацев.
	Feed::BlockContext context;
	Feed::Card card;
	card.id = QStringLiteral("select");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral("первый абзац"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);
	widget.show();
	QCoreApplication::processEvents();

	// When: протяжка мышью внутри текста.
	auto* block = widget.findChild<Feed::BlockWidget*>();
	QVERIFY(block != nullptr);
	QVERIFY(block->hasSelectableText());
	QTest::mousePress(block, Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
	QTest::mouseMove(block, QPoint(60, 2));
	QTest::mouseRelease(block, Qt::LeftButton, Qt::NoModifier, QPoint(60, 2));

	// Then: выделение появилось, и копируется именно оно.
	QVERIFY(widget.hasSelectedText());
	QVERIFY(!widget.selectedText().isEmpty());
	widget.copyToClipboard();
	QCOMPARE(QApplication::clipboard()->text(), widget.selectedText());

	// Then: снятие выделения возвращает копию целой карточки.
	widget.clearSelection();
	QVERIFY(!widget.hasSelectedText());
}

void TestFeed::tableBlockSelectsRowsAsMarkdown() {
	// Given: карточка с таблицей.
	Feed::MarkdownCardFormat markdownFormat;
	Feed::BlockContext context;
	context.format = &markdownFormat;
	Feed::Card card;
	card.id = QStringLiteral("table-select");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral(
		"| a | b |\n|---|---|\n| 1 | 2 |\n| 3 | 4 |"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);

	// Then: таблица — часть выделяемого текста карточки.
	auto* table = dynamic_cast<Feed::TableBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(table != nullptr);
	QVERIFY(table->hasSelectableText());
	QCOMPARE(table->selectableText(),
		QStringLiteral("a | b\n1 | 2\n3 | 4"));

	// When: выделена шапка и первая строка данных.
	const QString text = table->selectableText();
	const int from = 0;
	const int to = text.indexOf(QLatin1Char('\n'), text.indexOf(QLatin1Char('\n')) + 1);
	table->setSelectionRange(from, to);

	// Then: выделение превращается в таблицу markdown с разделителем.
	QCOMPARE(table->selectedText(from, to),
		QStringLiteral("| a | b |\n| --- | --- |\n| 1 | 2 |"));

	// When: выделена строка данных без шапки.
	const int rowFrom = text.indexOf(QStringLiteral("3 | 4"));
	table->setSelectionRange(rowFrom, text.size());

	// Then: заголовок таблицы в копию не входит.
	QCOMPARE(table->selectedText(rowFrom, text.size()),
		QStringLiteral("| 3 | 4 |"));

	// Then: таблица входит в содержимое карточки, а не теряется в копии.
	QVERIFY(widget.markdownText().contains(QStringLiteral("| 3 | 4 |")));
}

void TestFeed::listBlockSelectsEntriesAsMarkdown() {
	// Given: карточка со вложенным списком и начертаниями.
	Feed::MarkdownCardFormat markdownFormat;
	Feed::BlockContext context;
	context.format = &markdownFormat;
	Feed::Card card;
	card.id = QStringLiteral("list-select");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(
		QStringLiteral("- пункт **жирный**\n  - вложенный"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);

	// Then: список — часть выделяемого текста карточки.
	auto* list = dynamic_cast<Feed::ListBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(list != nullptr);
	QVERIFY(list->hasSelectableText());
	QCOMPARE(list->selectableText(),
		QStringLiteral("пункт жирный\nвложенный"));

	// When: выделен весь список.
	const int length = list->selectableText().size();
	list->setSelectionRange(0, length);

	// Then: пункты копируются строками markdown с отступом и разметкой.
	QCOMPARE(list->selectedText(0, length),
		QStringLiteral("- пункт **жирный**\n  - вложенный"));

	// When: выделен только второй пункт.
	const int secondFrom = list->selectableText().indexOf(QStringLiteral("вложенный"));
	list->setSelectionRange(secondFrom, length);

	// Then: копия содержит только его, с уровнем вложенности.
	QCOMPARE(list->selectedText(secondFrom, length),
		QStringLiteral("  - вложенный"));
}

void TestFeed::cardSelectsTableHeaderAcrossGesture() {
	// Given: карточка с таблицей на экране.
	Feed::MarkdownCardFormat markdownFormat;
	Feed::BlockContext context;
	context.format = &markdownFormat;
	Feed::Card card;
	card.id = QStringLiteral("table-header");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral(
		"| a | b |\n|---|---|\n| 1 | 2 |"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);
	widget.show();
	QCoreApplication::processEvents();

	auto* table = dynamic_cast<Feed::TableBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(table != nullptr);
	auto* header = table->grid()->horizontalHeader();

	// When: протяжка от шапки до строки данных — шапка не строка таблицы,
	// а отдельный виджет, и жест приходит в него.
	QTest::mousePress(header->viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(4, header->viewport()->height() / 2));
	QTest::mouseMove(table->grid()->viewport(),
		QPoint(4, table->grid()->viewport()->height() - 1));
	QTest::mouseRelease(table->grid()->viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(4, table->grid()->viewport()->height() - 1));

	// Then: выделена строка шапки, и она уходит в markdown с разделителем.
	QVERIFY(widget.hasSelectedText());
	QVERIFY2(widget.selectedText().startsWith(QStringLiteral("| a | b |")),
		qPrintable(widget.selectedText()));
	QCOMPARE(widget.selectedText().split(QLatin1Char('\n')).first(),
		QStringLiteral("| a | b |"));
	QCOMPARE(widget.selectedText().split(QLatin1Char('\n')).at(1),
		QStringLiteral("| --- | --- |"));
}

void TestFeed::listBlockKeepsCheckboxAndArrowWorking() {
	// Given: карточка с чек-листом.
	Feed::BlockContext context;
	Feed::Card card;
	card.id = QStringLiteral("list-checkbox");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(
		QStringLiteral("- [x] готово\n- [ ] не готово"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);
	widget.show();
	QCoreApplication::processEvents();

	auto* list = dynamic_cast<Feed::ListBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(list != nullptr);
	auto* item = list->treeWidget()->topLevelItem(0);
	QVERIFY(item != nullptr);
	const QRect rect = list->treeWidget()->visualItemRect(item);
	const int middle = rect.center().y() + Feed::kBlockMargin;

	// Then: слева от текста — флажок и отступ, там у списка своё действие.
	QVERIFY(!list->acceptsPointerPress(QPoint(4, middle)));
	// Then: текст пункта выделяется.
	QVERIFY(list->acceptsPointerPress(QPoint(rect.width() - 10, middle)));

	// When: щелчок по флажку.
	auto* viewport = list->treeWidget()->viewport();
	// Флажок стоит сразу за отступом уровня: между им и текстом.
	const int checkbox = list->treeWidget()->indentation() + 4;
	QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier,
		QPoint(checkbox, rect.center().y()));

	// Then: нажатие не превратилось в выделение, а флажок переключился.
	QVERIFY(!widget.hasSelectedText());
	QCOMPARE(item->checkState(0), Qt::Unchecked);
}

void TestFeed::cardSelectsTableAcrossGesture() {
	// Given: карточка с таблицей на экране.
	Feed::MarkdownCardFormat markdownFormat;
	Feed::BlockContext context;
	context.format = &markdownFormat;
	Feed::Card card;
	card.id = QStringLiteral("table-gesture");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral(
		"| a | b |\n|---|---|\n| 1 | 2 |"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);
	widget.show();
	QCoreApplication::processEvents();

	auto* table = dynamic_cast<Feed::TableBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(table != nullptr);
	auto* viewport = table->grid()->viewport();

	// When: протяжка мышью по строкам таблицы.
	QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
	QTest::mouseMove(viewport, QPoint(2, viewport->height() - 1));
	QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier,
		QPoint(2, viewport->height() - 1));

	// Then: выделение появилось, и это строки таблицы в markdown.
	QVERIFY(widget.hasSelectedText());
	QVERIFY(widget.selectedText().contains(QStringLiteral("| 1 | 2 |")));
}

void TestFeed::codeBlockHeightFitsItsLines() {
	// Given: карточка с длинным блоком кода без переносов под ширину.
	Feed::BlockContext context;
	Feed::Card card;
	card.id = QStringLiteral("height#card");
	card.style.padding = QMargins(8, 6, 8, 6);
	QStringList lines;
	for (int index = 0; index < 30; index++) {
		lines.append(QStringLiteral("int value%1 = %1;").arg(index));
	}
	card.blocks = Markdown::parse(QStringLiteral("```cpp\n")
		+ lines.join(QLatin1Char('\n')) + QStringLiteral("\n```"));

	Feed::CardWidget widget(card, context);
	auto* code = dynamic_cast<Feed::CodeBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(code != nullptr);
	PagedTextEditor* editor = code->editor();
	QVERIFY(editor != nullptr);

	const int width = 320;
	widget.resize(width, widget.heightForWidth(width));
	widget.placeParts(width);
	widget.show();
	QCoreApplication::processEvents();
	QTRY_VERIFY_WITH_TIMEOUT(!editor->isIndexing(), 10000);
	QCoreApplication::processEvents();

	// Then: высота блока включает отступы содержимого редактора, а не
	// только строки: 30 строк по одному интервалу плюс 4 px сверху и снизу.
	// Без них последняя строка срезана, а карточка ниже нужного.
	const int editorHeight = editor->height();
	const int lineSpacing = QFontMetrics(editor->font()).lineSpacing();
	QVERIFY2(editorHeight >= 30 * lineSpacing + 8,
		qPrintable(QStringLiteral("editor %1, expected lines %2 + 8")
			.arg(editorHeight).arg(30 * lineSpacing)));

	// Then: блок и карточка вмещают редактор целиком, без обрезки.
	QVERIFY(code->height() >= editorHeight);
	QVERIFY(widget.height() >= code->height());
}

void TestFeed::codeBlockIsFrozen() {
	// Given: карточка с блоком кода.
	Feed::BlockContext context;
	context.theme.codeFont = QFont(QStringLiteral("Courier New"), 12);
	Feed::Card card;
	card.id = QStringLiteral("code");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral(
		"```cpp\nint a = 1;\nint b = 2;\n```"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);
	widget.show();
	QCoreApplication::processEvents();

	// Then: редактор кода заморожен: он только для чтения, но ни масштаб,
	// ни прокрутку не меняет, а размер шрифта берёт из темы.
	auto* code = dynamic_cast<Feed::CodeBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(code != nullptr);
	QVERIFY(code->editor()->isReadOnly());
	QVERIFY(code->editor()->isFrozen());
	QCOMPARE(code->editor()->fontSize(), 12);

	// When: Ctrl+колесо над кодом.
	const int scroll = code->editor()->verticalScrollBar()->value();
	const int height = code->heightForWidth(300);
	QWheelEvent zoom(QPointF(10, 10), QPointF(10, 10), QPoint(),
		QPoint(0, 120), Qt::NoButton, Qt::ControlModifier,
		Qt::NoScrollPhase, false);
	QApplication::sendEvent(code->editor()->viewport(), &zoom);
	QCoreApplication::processEvents();

	// Then: размер шрифта прежний — масштаб задаёт только тема, а жест
	// ушёл владельцу: лента прокручивает себя, а не код.
	QCOMPARE(code->editor()->fontSize(), 12);
	QVERIFY(!zoom.isAccepted());
	QCOMPARE(code->editor()->verticalScrollBar()->value(), scroll);
	// Then: раскладка карточки не сломалась — высота блока та же.
	QCOMPARE(code->heightForWidth(300), height);
}

void TestFeed::codeBlockTakesPartInCardSelection() {
	// Given: карточка из абзаца и блока кода.
	Feed::MarkdownCardFormat markdownFormat;
	Feed::BlockContext context;
	context.theme.codeFont = QFont(QStringLiteral("Courier New"), 12);
	context.format = &markdownFormat;
	Feed::Card card;
	card.id = QStringLiteral("code-select");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral(
		"текст\n```cpp\nint a = 1;\nint b = 2;\n```"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);

	// Then: блок кода — часть выделяемого текста карточки, как таблица и
	// список.
	Feed::CodeBlockWidget* code = nullptr;
	for (auto* block : widget.findChildren<Feed::BlockWidget*>()) {
		if (auto* candidate = dynamic_cast<Feed::CodeBlockWidget*>(block)) {
			code = candidate;
		}
	}
	QVERIFY(code != nullptr);
	QVERIFY(code->hasSelectableText());
	QCOMPARE(code->selectableText(), QStringLiteral("int a = 1;\nint b = 2;"));

	// When: всё содержимое карточки выделено с клавиатуры.
	widget.show();
	widget.setFocus();
	QCoreApplication::processEvents();
	QTest::keyClick(&widget, Qt::Key_A, Qt::ControlModifier);
	QCoreApplication::processEvents();

	// Then: код входит в выделение в ограждении markdown — так он вставится
	// обратно блоком кода, а не строкой без языка.
	QVERIFY(widget.hasSelectedText());
	QCOMPARE(widget.selectedText(), QStringLiteral(
		"текст\n```cpp\nint a = 1;\nint b = 2;\n```"));

	// When: выделен только кусок кода.
	const QString text = code->selectableText();
	const int from = text.indexOf(QStringLiteral("int b"));
	code->setSelectionRange(from, text.size());

	// Then: кусок тоже уходит с ограждением и языком блока.
	QCOMPARE(code->selectedText(from, text.size()),
		QStringLiteral("```cpp\nint b = 2;\n```"));

	// Then: поведение редактора согласовано с карточкой: своё выделение
	// мышью и автопрокрутка выключены, иначе жест не дошёл бы до карточки.
	QVERIFY(!code->editor()->isMouseSelectionEnabled());
	QVERIFY(!code->editor()->isSelectionAutoScrollEnabled());
}

void TestFeed::cardSelectsCodeByMouseDrag() {
	// Given: карточка только с блоком кода, показанная на экране.
	Feed::MarkdownCardFormat markdownFormat;
	Feed::BlockContext context;
	context.theme.codeFont = QFont(QStringLiteral("Courier New"), 12);
	context.format = &markdownFormat;
	Feed::Card card;
	card.id = QStringLiteral("code-drag");
	card.style.padding = QMargins(8, 6, 8, 6);
	card.blocks = Markdown::parse(QStringLiteral(
		"```\nfirst line\nsecond line\n```"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);
	widget.show();
	QCoreApplication::processEvents();

	auto* code = dynamic_cast<Feed::CodeBlockWidget*>(
		widget.findChild<Feed::BlockWidget*>());
	QVERIFY(code != nullptr);
	QTRY_VERIFY_WITH_TIMEOUT(!code->editor()->isIndexing(), 10000);
	QCoreApplication::processEvents();

	// When: протяжка мышью по тексту кода — событие приходит в область
	// редактора, а выделение ведёт карточка.
	QWidget* target = code->editor()->viewport();
	const QPoint start = target->mapFrom(&widget, QPoint(10, code->geometry().top() + 8));
	const QPoint finish = target->mapFrom(&widget,
		QPoint(10, code->geometry().top() + code->height() - 4));
	QTest::mousePress(target, Qt::LeftButton, Qt::NoModifier, start);
	QTest::mouseMove(target, finish);
	QTest::mouseRelease(target, Qt::LeftButton, Qt::NoModifier, finish);
	QCoreApplication::processEvents();

	// Then: выделение появилось и содержит код с ограждением.
	QVERIFY(widget.hasSelectedText());
	QVERIFY(widget.selectedText().contains(QStringLiteral("first line")));
	QVERIFY(widget.selectedText().startsWith(QStringLiteral("```")));

	// Then: вид не уехал — автопрокрутка выделения выключена.
	QCOMPARE(code->editor()->verticalScrollBar()->value(), 0);
}

void TestFeed::feedScrollsOverFrozenCode() {
	// Given: лента длиннее области, в каждой записи блок кода.
	Feed::View view;
	view.resize(400, 200);
	QVector<Feed::Entry> entries;
	for (int index = 0; index < 12; index++) {
		entries.append(makeCodeEntry(QStringLiteral("c%1").arg(index), index + 1));
	}
	view.setEntries(entries);
	view.show();
	QCoreApplication::processEvents();

	// Находим редактор кода и ставим ленту в начало: тогда колесо вниз
	// действительно должно её прокрутить.
	view.scrollToStart();
	QCoreApplication::processEvents();
	auto* editor = view.findChild<PagedTextEditor*>();
	QVERIFY(editor != nullptr);
	QVERIFY(editor->isFrozen());

	const int before = view.verticalScrollBar()->value();

	// When: обычное колесо над блоком кода.
	QWheelEvent wheel(QPointF(10, 10), QPointF(10, 10), QPoint(),
		QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
		Qt::NoScrollPhase, false);
	QApplication::sendEvent(editor->viewport(), &wheel);
	QCoreApplication::processEvents();

	// Then: код колесо не взял — событие осталось необработанным, и Qt для
	// настоящего колеса отдаёт его родителю.
	QVERIFY(!wheel.isAccepted());

	// Then: то же событие, доставленное ленте (как сделал бы Qt), её
	// прокручивает: жест ушёл владельцу, а не застрял в коде.
	QCoreApplication::sendEvent(view.viewport(), &wheel);
	QCoreApplication::processEvents();
	QVERIFY(view.verticalScrollBar()->value() > before);
}

namespace {

/// Пользовательский формат карточки: проверяет, что виджеты не зашивают
/// markdown, а отдают данные формату из `BlockContext`.
class BracketCardFormat final : public Feed::IFeedCardFormat {
public:
	QString name() const override {
		return QStringLiteral("brackets");
	}

	QString mimeType() const override {
		return QStringLiteral("text/x-brackets");
	}

	Markdown::BlockList parseBlocks(const QString& text) const override {
		Markdown::TextRun run;
		run.text = text;
		Markdown::Paragraph paragraph;
		paragraph.runs = { run };
		Markdown::TextBlock textBlock;
		textBlock.paragraphs = { paragraph };
		Markdown::Block block;
		block.content = textBlock;
		return { block };
	}

	QString serializeBlocks(const Markdown::BlockList& blocks) const override {
		return QStringLiteral("CARD[") + Markdown::toPlainText(blocks)
			+ QStringLiteral("]");
	}

	QString serializeTableRange(const Markdown::TableBlock&,
		int firstRow, int lastRow) const override {
		return QStringLiteral("TABLE[%1:%2]").arg(firstRow).arg(lastRow);
	}

	QString serializeListRange(const Markdown::ListBlock&,
		int firstIndex, int lastIndex) const override {
		return QStringLiteral("LIST[%1:%2]").arg(firstIndex).arg(lastIndex);
	}

	QString serializeCodeRange(const Markdown::CodeBlock&,
		int from, int to) const override {
		return QStringLiteral("CODE[%1:%2]").arg(from).arg(to);
	}
};

} // namespace

void TestFeed::cardUsesCustomDataFormat() {
	BracketCardFormat format;
	Feed::BlockContext context;
	context.format = &format;

	Feed::Card card;
	card.id = QStringLiteral("custom-format");
	card.blocks = format.parseBlocks(QStringLiteral("привет"));
	// Остальные типы блоков разберём общим парсером markdown, а текст для
	// буфера обмена из них будет собирать наш формат.
	card.blocks += Markdown::parse(QStringLiteral(
		"| a | b |\n|---|---|\n| 1 | 2 |\n| 3 | 4 |\n\n"
		"- один\n- два\n\n"
		"```cpp\nint a = 1;\n```"));

	QCOMPARE(context.format->name(), QStringLiteral("brackets"));
	QCOMPARE(context.format->mimeType(), QStringLiteral("text/x-brackets"));

	Feed::CardWidget widget(card, context);
	widget.resize(300, widget.heightForWidth(300));
	widget.placeParts(300);

	// Копия карточки целиком идёт через формат, шапки и markdown-разметки нет.
	QVERIFY(widget.markdownText().startsWith(QStringLiteral("CARD[")));
	QVERIFY(widget.markdownText().contains(QStringLiteral("привет")));
	widget.copyToClipboard();
	QCOMPARE(QApplication::clipboard()->text(), widget.markdownText());

	// Блоки выделяются в синтаксисе внешнего формата.
	Feed::TableBlockWidget* table = nullptr;
	Feed::ListBlockWidget* list = nullptr;
	Feed::CodeBlockWidget* code = nullptr;
	for (auto* block : widget.findChildren<Feed::BlockWidget*>()) {
		if (auto* t = dynamic_cast<Feed::TableBlockWidget*>(block)) {
			table = t;
		}
		else if (auto* l = dynamic_cast<Feed::ListBlockWidget*>(block)) {
			list = l;
		}
		else if (auto* c = dynamic_cast<Feed::CodeBlockWidget*>(block)) {
			code = c;
		}
	}
	QVERIFY(table && list && code);

	const QString tableText = table->selectableText();
	const int tableTo = tableText.indexOf(QLatin1Char('\n'),
		tableText.indexOf(QLatin1Char('\n')) + 1);
	QCOMPARE(table->selectedText(0, tableTo), QStringLiteral("TABLE[0:1]"));
	QCOMPARE(list->selectedText(0, list->selectableText().size()),
		QStringLiteral("LIST[0:1]"));
	QCOMPARE(code->selectedText(0, 5), QStringLiteral("CODE[0:5]"));

	// Выделение всей карточки собирается из вывода формата блоков.
	widget.show();
	widget.setFocus();
	QCoreApplication::processEvents();
	QTest::keyClick(&widget, Qt::Key_A, Qt::ControlModifier);
	QCoreApplication::processEvents();

	QVERIFY(widget.hasSelectedText());
	const QString selected = widget.selectedText();
	QVERIFY2(selected.contains(QStringLiteral("TABLE[0:2]")),
		qPrintable(selected));
	QVERIFY(selected.contains(QStringLiteral("LIST[0:1]")));
	QVERIFY(selected.contains(QStringLiteral("CODE[0:10]")));

	// Без формата в BlockContext библиотека не подставляет markdown сама:
	// копируется простой текст блоков без разметки.
	context.format = nullptr;
	Feed::Card plainCard;
	plainCard.id = QStringLiteral("no-format");
	plainCard.blocks = Markdown::parse(QStringLiteral("текст **жирный**"));
	Feed::CardWidget plainWidget(plainCard, context);
	QCOMPARE(plainWidget.markdownText(), QStringLiteral("текст жирный"));
}

void TestFeed::imageBlockUsesMediaProviderBytes() {
	QImage source(64, 32, QImage::Format_RGB32);
	source.fill(Qt::red);
	QByteArray png;
	QBuffer buffer(&png);
	buffer.open(QIODevice::WriteOnly);
	QVERIFY(source.save(&buffer, "PNG"));

	const QString hash = QString(64, QLatin1Char('a'));
	const QString mediaSource = QStringLiteral("media:") + hash;
	Feed::BlockContext context;
	int providerCalls = 0;
	context.media = [&](const QString& url) -> QByteArray {
		providerCalls++;
		return url == mediaSource ? png : QByteArray();
	};

	Markdown::Block block;
	Markdown::ImageBlock image;
	image.source = mediaSource;
	image.alt = QStringLiteral("картинка");
	block.content = image;
	QWidget host;
	Feed::ImageBlockWidget widget(block, image, context, &host);

	QVERIFY(providerCalls >= 1);
	QCOMPARE(widget.imageSize(), QSize(64, 32));
	// Крупная картинка уменьшается под ширину карточки, а не обрезается.
	widget.setGeometry(0, 0, 32, widget.heightForWidth(32));
	QResizeEvent resizeEvent(widget.size(), QSize(640, 480));
	QCoreApplication::sendEvent(&widget, &resizeEvent);
	QCOMPARE(widget.width(), 32);
	QCOMPARE(widget.heightForWidth(32), 16 + 2 * Feed::kBlockMargin);
	auto* imageLabel = widget.findChild<QLabel*>(QStringLiteral("FeedImage"));
	QVERIFY(imageLabel);
	QVERIFY(!imageLabel->pixmap().isNull());
	QCOMPARE(qRound(imageLabel->pixmap().deviceIndependentSize().width()), 32);
}

void TestFeed::jpegAndPngSupportedByImageBlock() {
	QVERIFY(QImageReader::supportedImageFormats().contains("jpg"));
	QVERIFY(QImageReader::supportedImageFormats().contains("png"));

	QImage source(48, 24, QImage::Format_RGB32);
	source.fill(QColor(220, 90, 30));
	const auto verifyFormat = [&](const char* format, char hashChar) -> void {
		QByteArray bytes;
		QBuffer buffer(&bytes);
		buffer.open(QIODevice::WriteOnly);
		QVERIFY(source.save(&buffer, format));

		Feed::BlockContext context;
		context.media = [bytes](const QString&) { return bytes; };
		Markdown::ImageBlock image;
		image.source = QStringLiteral("media:")
			+ QString(64, QLatin1Char(hashChar));
		image.data = bytes;
		Markdown::Block block;
		block.content = image;
		Feed::ImageBlockWidget widget(block, image, context);
		QCOMPARE(widget.imageSize(), QSize(48, 24));
		auto* label = widget.findChild<QLabel*>(QStringLiteral("FeedImage"));
		QVERIFY(label);
		QVERIFY(!label->pixmap().isNull());
	};
	verifyFormat("JPG", 'a');
	verifyFormat("PNG", 'b');
}

void TestFeed::videoBlockOpensOnlyOnRequest() {
	Markdown::Block block;
	Markdown::VideoBlock video;
	video.source = QStringLiteral("media:") + QString(64, QLatin1Char('b'));
	video.alt = QStringLiteral("видео");
	block.content = video;

	QString openedSource;
	Feed::BlockContext context;
	context.openMedia = [&](const QString& source) {
		openedSource = source;
	};

	Feed::VideoBlockWidget widget(block, video, context);
	widget.resize(320, widget.heightForWidth(320));
	QVERIFY(widget.heightForWidth(320) >= 120);
	QCOMPARE(widget.hasSelectableText(), false);
	QCOMPARE(openedSource, QString());

	auto* button = widget.findChild<QPushButton*>(
		QStringLiteral("FeedVideoOpenButton"));
	QVERIFY(button);
	button->click();
	QCOMPARE(openedSource, video.source);
}

void TestFeed::fileBlockOpensOnlyOnRequest() {
	Markdown::Block block;
	Markdown::FileBlock file;
	file.source = QStringLiteral("media:") + QString(64, QLatin1Char('c'));
	file.name = QStringLiteral("архив.customext");
	block.content = file;

	QString openedSource;
	QString openedName;
	int mediaReads = 0;
	Feed::BlockContext context;
	context.media = [&](const QString&) {
		mediaReads++;
		return QByteArray();
	};
	context.openFile = [&](const QString& source, const QString& name) {
		openedSource = source;
		openedName = name;
	};

	Feed::FileBlockWidget widget(block, file, context);
	widget.resize(360, widget.heightForWidth(360));
	QVERIFY(widget.heightForWidth(360) >= 62);
	QCOMPARE(widget.hasSelectableText(), false);
	QCOMPARE(mediaReads, 0);
	QCOMPARE(openedSource, QString());

	auto* button = widget.findChild<QPushButton*>(
		QStringLiteral("FeedFileOpenButton"));
	QVERIFY(button);
	button->click();
	QCOMPARE(openedSource, file.source);
	QCOMPARE(openedName, file.name);
	QCOMPARE(mediaReads, 0);

	QVERIFY(dynamic_cast<Feed::FileBlockWidget*>(
		Feed::createBlockWidget(block, context, &widget)) != nullptr);
}

void TestFeed::attachmentGroupRendersMosaicAndFiles() {
	QByteArray pngBytes;
	QBuffer buffer(&pngBytes);
	buffer.open(QIODevice::WriteOnly);
	QImage image(80, 60, QImage::Format_RGB32);
	image.fill(Qt::green);
	QVERIFY(image.save(&buffer, "PNG"));

	QString markdown = QStringLiteral("подпись альбома\n\n");
	QVector<QString> imageSources;
	for (int i = 0; i < 4; i++) {
		const QString source = QStringLiteral("media:%1")
			.arg(QString(64, QLatin1Char('1' + i)));
		imageSources.append(source);
		markdown += QStringLiteral("![фото %1](%2)\n").arg(i + 1).arg(source);
	}
	const QString fileSource1 = QStringLiteral("media:%1")
		.arg(QString(64, QLatin1Char('a')));
	const QString fileSource2 = QStringLiteral("media:%1")
		.arg(QString(64, QLatin1Char('b')));
	markdown += QStringLiteral("\n!file[первый.pdf](%1)\n!file[второй.custom](%2)")
		.arg(fileSource1, fileSource2);

	Feed::Card card;
	card.id = QStringLiteral("group-card");
	card.blocks = Markdown::parse(markdown);
	QCOMPARE(card.blocks.size(), 7);

	int mediaCalls = 0;
	QString openedMedia;
	QString openedFileSource;
	QString openedFileName;
	Feed::BlockContext context;
	context.media = [&](const QString&) {
		mediaCalls++;
		return pngBytes;
	};
	context.openMedia = [&](const QString& source) {
		openedMedia = source;
	};
	context.openFile = [&](const QString& source, const QString& name) {
		openedFileSource = source;
		openedFileName = name;
	};

	Feed::CardWidget cardWidget(card, context);
	cardWidget.resize(480, cardWidget.heightForWidth(480));
	cardWidget.placeParts(480);

	QVector<Feed::AttachmentGroupWidget*> groups;
	for (auto* child : cardWidget.findChildren<Feed::BlockWidget*>()) {
		if (auto* groupWidget = dynamic_cast<Feed::AttachmentGroupWidget*>(child)) {
			groups.append(groupWidget);
		}
	}
	QCOMPARE(groups.size(), 1);
	Feed::AttachmentGroupWidget* group = groups.at(0);
	QCOMPARE(group->itemCount(), 6);
	QCOMPARE(mediaCalls, 4);

	const QRect r0 = group->itemRect(0);
	const QRect r1 = group->itemRect(1);
	const QRect r2 = group->itemRect(2);
	const QRect r4 = group->itemRect(4);
	const QRect r5 = group->itemRect(5);
	QVERIFY(r0.isValid());
	QCOMPARE(r0.y(), r1.y());
	QVERIFY(r1.x() > r0.x());
	QVERIFY(r2.y() > r0.y());
	QVERIFY(r4.y() > group->itemRect(3).bottom());
	QVERIFY(r5.y() > r4.y());
	for (int i = 0; i < group->itemCount(); i++) {
		for (int j = i + 1; j < group->itemCount(); j++) {
			QVERIFY(!group->itemRect(i).intersects(group->itemRect(j)));
		}
	}

	const QString markdownOut = cardWidget.markdownText();
	for (const auto& source : imageSources) {
		QVERIFY(markdownOut.contains(source));
	}
	QVERIFY(markdownOut.contains(fileSource1));
	QVERIFY(markdownOut.contains(fileSource2));

	group->openItem(0);
	QCOMPARE(openedMedia, imageSources.at(0));
	group->openItem(4);
	QCOMPARE(openedFileSource, fileSource1);
	QCOMPARE(openedFileName, QStringLiteral("первый.pdf"));
	QTest::mouseClick(group, Qt::LeftButton, Qt::NoModifier, r1.center());
	QCOMPARE(openedMedia, imageSources.at(1));

	// Одиночное вложение и вложения, разделённые текстом, не собираются в группу.
	Feed::Card singleCard;
	singleCard.id = QStringLiteral("single-card");
	singleCard.blocks = Markdown::parse(
		QStringLiteral("![одно](%1)\n\nтекст\n\n![другое](%2)")
			.arg(imageSources.at(0), imageSources.at(1)));
	Feed::CardWidget singleCardWidget(singleCard, context);
	int groupCount = 0;
	int singleImages = 0;
	for (auto* child : singleCardWidget.findChildren<Feed::BlockWidget*>()) {
		if (dynamic_cast<Feed::AttachmentGroupWidget*>(child)) {
			groupCount++;
		}
		else if (dynamic_cast<Feed::ImageBlockWidget*>(child)) {
			singleImages++;
		}
	}
	QCOMPARE(groupCount, 0);
	QCOMPARE(singleImages, 2);
}

void TestFeed::stickerBlockUsesThemeSizeAndDrawsImage() {
	QPixmap source(100, 80);
	source.fill(Qt::blue);

	Feed::BlockContext context;
	context.stickers = [source](const QString& id) -> QPixmap {
		return id == QLatin1String("fun/cat") ? source : QPixmap();
	};
	context.stickerMaxWidth = 180;
	context.stickerMaxHeight = 150;
	context.stickerPlaceholderHeight = 100;

	Markdown::StickerBlock sticker;
	sticker.stickerId = QStringLiteral("fun/cat");
	sticker.name = QStringLiteral("cat");
	sticker.packName = QStringLiteral("fun");
	Markdown::Block block;
	block.content = sticker;

	Feed::StickerBlockWidget widget(block, sticker, context);
	QCOMPARE(widget.targetSize(400), QSize(180, 144));
	QCOMPARE(widget.heightForWidth(400), 144 + 2 * Feed::kBlockMargin);
	QCOMPARE(widget.hasSelectableText(), false);
	QVERIFY(widget.heightForWidth(400) > 120);

	QImage canvas(widget.width() > 0 ? 200 : 200,
		widget.heightForWidth(200), QImage::Format_RGB32);
	canvas.fill(Qt::black);
	widget.setGeometry(0, 0, 200, widget.heightForWidth(200));
	widget.render(&canvas);
	QCOMPARE(canvas.pixelColor(10, 10), QColor(Qt::blue));

	// Недоступный стикер даёт аккуратную рамку-заглушку заданной высоты.
	Markdown::StickerBlock missing;
	missing.stickerId = QStringLiteral("unknown/nope");
	missing.name = QStringLiteral("nope");
	Markdown::Block missingBlock;
	missingBlock.content = missing;
	Feed::StickerBlockWidget placeholder(missingBlock, missing, context);
	QCOMPARE(placeholder.targetSize(400).height(), 100);
	QVERIFY(placeholder.heightForWidth(400) > 100);

	// Видео-стикер: плей-карточка из stickerMedia и обработчик клика.
	int openedCount = 0;
	Feed::StickerMedia openedMedia;
	context.stickerMedia = [](const QString& id) -> Feed::StickerMedia {
		Feed::StickerMedia m;
		if (id == QLatin1String("fun/clip")) {
			m.data = QByteArray("video-bytes", 11);
			m.mime = QStringLiteral("video/mp4");
			m.name = QStringLiteral("clip");
		}
		return m;
	};
	context.openStickerMedia = [&openedCount, &openedMedia](
		const Feed::StickerMedia& m) {
		openedCount++;
		openedMedia = m;
	};
	Markdown::StickerBlock vid;
	vid.stickerId = QStringLiteral("fun/clip");
	vid.name = QStringLiteral("clip");
	vid.packName = QStringLiteral("fun");
	Markdown::Block vidBlock;
	vidBlock.content = vid;
	Feed::StickerBlockWidget videoWidget(vidBlock, vid, context);
	videoWidget.setGeometry(0, 0, 200, videoWidget.heightForWidth(200));
	const QSize vsize = videoWidget.targetSize(400);
	QVERIFY(vsize.width() == 180);
	QTest::mouseClick(&videoWidget, Qt::LeftButton, Qt::NoModifier,
		QPoint(Feed::kBlockMargin + 4, Feed::kBlockMargin + 4));
	QCOMPARE(openedCount, 1);
	QCOMPARE(openedMedia.mime, QStringLiteral("video/mp4"));
}

QTEST_MAIN(TestFeed)
#include "test_feed.moc"
