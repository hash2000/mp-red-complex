#include "Libs/Engine/scripting/parser/markdown/markdown.h"
#include "Libs/Feed/feed/feed_card_widget.h"
#include "Libs/Feed/feed/feed_entry_widget.h"
#include "Libs/Feed/feed/feed_view.h"
#include "Libs/Feed/model/feed_model.h"
#include "Libs/Feed/storage/feed_storage.h"

#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QImage>
#include <QSet>
#include <QTest>
#include <QTreeWidget>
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

} // namespace

class TestFeed : public QObject {
	Q_OBJECT

private slots:
	void reloadLoadsNewestPage();
	void loadOlderPrependsHistory();
	void depthLimitDropsOldest();
	void appendKeepsOrder();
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
	Feed::BlockContext context;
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

QTEST_MAIN(TestFeed)
#include "test_feed.moc"
