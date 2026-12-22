#include <QtTest/QtTest>

#include "Libs/Board/board_theme.h"
#include "Libs/Board/board_types.h"
#include "Libs/Board/item/board_card.h"
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/item/board_line.h"
#include "Libs/Board/item/board_header_card.h"
#include "Libs/Board/item/board_text_card.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/model/board_connection_path.h"
#include "Libs/Board/view/board_view.h"
#include "board_test_support.h"

#include <QFontMetricsF>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QSet>
#include <QTemporaryDir>
#include <QTextEdit>

#include <cmath>

namespace {

bool fuzzyEqual(qreal left, qreal right, qreal epsilon = 0.001) {
	return std::abs(left - right) <= epsilon;
}

QString longText() {
	return QStringLiteral(
		"Строка первая с достаточно длинным текстом\n"
		"Строка вторая с достаточно длинным текстом\n"
		"Строка третья с достаточно длинным текстом\n"
		"Строка четвёртая с достаточно длинным текстом\n"
		"Строка пятая с достаточно длинным текстом\n"
		"Строка шестая с достаточно длинным текстом");
}

BoardTextCard* addTextCard(Board& board, const QRectF& rect,
	const QString& text = QStringLiteral("текст")) {
	return board.addTextCard(rect, text);
}

} // namespace

class TestBoard : public QObject {
	Q_OBJECT

private slots:
	// Модель и карточки.
	void textCardDefaults();
	void headerCardDefaults();
	void headerCardContent();
	void connectionSelectionIsExclusive();
	void connectionRouting();
	void connectionOrthogonalMiddle();
	void autoFontShrinksAndRestores();
	void manualFontSizeDoesNotShrink();
	void textStyleProperties();
	void transparentBackground();
	void scaleModeDefaultsAndOverrides();
	void captionDoesNotGrowCard();
	void captionPlacements();
	void textAutoFitAccountsForInsideCaption();
	void zOrderOperations();
	void localLockGlyphAppearsOnItem();
	void boardOptions();
	void selectionRules();
	void lockRemovesSelection();
	void unlockClearsRemoteLock();
	void remoteLockClearsSelection();
	void rubberBandModelOnlyFullyEnclosed();
	void copyPastePreservesSelectionAndConnections();
	void undoRedoRestoresContent();
	void undoDisabledByOption();
	void undoRestoresLockAndZOrder();
	void abortBatchRollsBack();
	void connectionsFollowCards();
	void removingCardRemovesConnections();
	void lineProperties();
	void serializationRoundTrip();
	void serializationRejectsBrokenData();
	void restoredBoardKeepsItemCallbacks();
	void themeLoadsFromFile();

	// Вид и взаимодействие.
	void viewClickSelectsAndDeselects();
	void viewCtrlClickTogglesSelection();
	void viewCtrlDoubleClickKeepsGroupSelection();
	void viewClickOnLockedDoesNothing();
	void viewDragMovesCard();
	void viewDragUpdatesBeforeRelease();
	void viewDragMovesLine();
	void viewDragMovesLinePoint();
	void viewRubberBandSelectsFullyEnclosed();
	void viewWheelZooms();
	void viewRightDragPans();
	void viewRightDragGlides();
	void viewCornerScalingPreservesAspect();
	void viewCornerScalingStretch();
	void viewHeaderResizeKeepsHeight();
	void viewHeaderContentButtonSignal();
	void viewHeaderDoubleClickEditsTitle();
	void viewConnectionClickSelects();
	void viewConnectionPaintsAfterPan();
	void viewConnectionNeedsTarget();
	void viewEditingCommitsText();
	void viewEditingCancelRestoresText();
	void viewEditingShrinksAutoFont();
	void viewPaintsRemoteLockFrame();
	void viewPaintsWithoutCrash();
};

void TestBoard::textCardDefaults() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 240.0, 120.0),
		QStringLiteral("Привет"));
	QVERIFY(card != nullptr);
	QCOMPARE(board.itemCount(), 1);
	QVERIFY(card->kind() == BoardItem::Kind::TextCard);
	QVERIFY(!card->id().isEmpty());
	QVERIFY(fuzzyEqual(card->fontSize(), 12.0));
	QVERIFY(card->autoFontSize());
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), 12.0));
	QVERIFY(card->scaleMode() == BoardScaleMode::PreserveAspect);
	QVERIFY(card->autoFontSize());
	QVERIFY(!card->bold());
	QVERIFY(!card->italic());
	QVERIFY(!card->strikeOut());
	QVERIFY(card->horizontalAlign() == BoardTextAlign::Left);
	QVERIFY(card->verticalAlign() == BoardVerticalAlign::Top);
	QVERIFY(card->background().alpha() > 0);
	QVERIFY(!card->selected());
}

void TestBoard::headerCardDefaults() {
	Board board;
	BoardHeaderCard* card = board.addHeaderCard(
		QRectF(10.0, 20.0, 280.0, 56.0), QStringLiteral("Заголовок"));
	QVERIFY(card != nullptr);
	QVERIFY(card->kind() == BoardItem::Kind::HeaderCard);
	QVERIFY(card->scaleMode() == BoardScaleMode::PreserveAspect);
	QCOMPARE(card->background(), board.defaultCardBackground());
	QCOMPARE(card->title(), QStringLiteral("Заголовок"));
	QVERIFY(!card->verticalResizeAllowed());
	QVERIFY(card->connectionsAllowed());
	QVERIFY(card->content().isEmpty());
	QCOMPARE(card->contentMimeTypes(), QStringList{ QStringLiteral("text/plane") });
	QCOMPARE(card->contentType(), QStringLiteral("text/plane"));
}

void TestBoard::headerCardContent() {
	Board board;
	BoardHeaderCard* header = board.addHeaderCard(
		QRectF(10.0, 20.0, 280.0, 56.0), QStringLiteral("JSON"));
	header->setContent(QStringLiteral("{\"a\": 1}"),
		{ QStringLiteral("application/json"), QStringLiteral("text/plain") });
	QCOMPARE(header->content(), QStringLiteral("{\"a\": 1}"));
	QCOMPARE(header->contentMimeTypes(),
		QStringList({ QStringLiteral("application/json"),
			QStringLiteral("text/plain") }));
	QCOMPARE(header->contentType(), QStringLiteral("application/json"));
	header->setContentDocumentId(QStringLiteral("text-document"));

	const QPointF buttonCenter = header->contentButtonRect().center();
	QVERIFY(header->contentButtonAt(buttonCenter));
	QVERIFY(!header->contentButtonAt(header->contentButtonRect().topLeft()
		- QPointF(2.0, 2.0), 0.0));

	const QJsonObject json = header->toJson();
	BoardHeaderCard clone;
	QString error;
	QVERIFY2(clone.fromJson(json, &error), qPrintable(error));
	QCOMPARE(clone.title(), header->title());
	QCOMPARE(clone.content(), header->content());
	QCOMPARE(clone.contentMimeTypes(), header->contentMimeTypes());
	QCOMPARE(clone.contentType(), header->contentType());
	QCOMPARE(clone.contentDocumentId(), header->contentDocumentId());
}

void TestBoard::connectionSelectionIsExclusive() {
	Board board;
	auto* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 60.0));
	auto* second = addTextCard(board, QRectF(300.0, 0.0, 100.0, 60.0));
	const QString id = board.connectCards(first, BoardCardHandle::RightConnection,
		second, BoardCardHandle::LeftConnection);
	QVERIFY(!id.isEmpty());

	board.selectOnly(QList<BoardItem*>{ first, second });
	board.selectConnection(id);
	QCOMPARE(board.selectedConnectionId(), id);
	QCOMPARE(board.selectedCount(), 0);
	QVERIFY(board.selectedItems().isEmpty());

	board.selectOnly(QList<BoardItem*>{ first });
	QVERIFY(board.selectedConnectionId().isEmpty());

	board.selectConnection(id);
	board.removeConnection(id);
	QVERIFY(board.selectedConnectionId().isEmpty());
}

void TestBoard::connectionRouting() {
	Board board;
	auto* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 60.0));
	auto* second = addTextCard(board, QRectF(300.0, 0.0, 100.0, 60.0));
	const QString id = board.connectCards(first, BoardCardHandle::RightConnection,
		second, BoardCardHandle::LeftConnection, BoardConnectionRouting::Curved);
	QVERIFY(!id.isEmpty());
	QCOMPARE(board.connections().first().routing,
		BoardConnectionRouting::Curved);

	board.setConnectionRouting(id, BoardConnectionRouting::Orthogonal);
	QCOMPARE(board.connections().first().routing,
		BoardConnectionRouting::Orthogonal);

	board.setDefaultConnectionRouting(BoardConnectionRouting::Curved);
	const QString secondId = board.connectCards(first,
		BoardCardHandle::BottomConnection, second,
		BoardCardHandle::TopConnection);
	QVERIFY(!secondId.isEmpty());
	QCOMPARE(board.connections().last().routing,
		BoardConnectionRouting::Curved);

	const QJsonObject json = board.toJson();
	Board restored;
	QString error;
	QVERIFY2(restored.fromJson(json, &error), qPrintable(error));
	QCOMPARE(restored.defaultConnectionRouting(),
		BoardConnectionRouting::Curved);
	QCOMPARE(restored.connections().first().routing,
		BoardConnectionRouting::Orthogonal);
}

void TestBoard::connectionOrthogonalMiddle() {
	Board board;
	BoardTextCard* first = board.addTextCard(
		QRectF(0.0, 0.0, 100.0, 60.0));
	BoardTextCard* second = board.addTextCard(
		QRectF(400.0, 200.0, 100.0, 60.0));
	const QString id = board.connectCards(first,
		BoardCardHandle::RightConnection, second,
		BoardCardHandle::LeftConnection, BoardConnectionRouting::Orthogonal);
	QVERIFY(!id.isEmpty());

	const auto middleX = [&board] {
		const BoardConnection& connection = board.connections().first();
		const BoardCard* from = board.cardById(connection.fromCardId);
		const BoardCard* to = board.cardById(connection.toCardId);
		const QPainterPath path = boardConnectionPath(connection,
			from->rect(), to->rect());
		if (path.elementCount() < 4) {
			return 0.0;
		}
		return path.elementAt(2).x;
	};
	const qreal expected = (first->rect().center().x()
		+ second->rect().center().x()) / 2.0;
	QVERIFY(fuzzyEqual(middleX(), expected, 0.5));

	second->setRect(QRectF(800.0, 200.0, 100.0, 60.0));
	const qreal moved = (first->rect().center().x()
		+ second->rect().center().x()) / 2.0;
	QVERIFY(fuzzyEqual(middleX(), moved, 0.5));
}

void TestBoard::autoFontShrinksAndRestores() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 120.0, 50.0));
	card->setText(longText());
	QVERIFY(card->autoFontSize());
	QVERIFY(card->effectiveFontSize() < 12.0);
	QVERIFY(card->effectiveFontSize() >= 4.0);
	const qreal shrunk = card->effectiveFontSize();

	card->setRect(QRectF(0.0, 0.0, 600.0, 400.0));
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), 12.0));

	card->setRect(QRectF(0.0, 0.0, 120.0, 50.0));
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), shrunk, 0.2));

	card->setText(QStringLiteral("коротко"));
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), 12.0));
}

void TestBoard::manualFontSizeDoesNotShrink() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 120.0, 50.0));
	card->setText(longText());
	card->setFontSize(18.0);

	QVERIFY(!card->autoFontSize());
	QVERIFY(fuzzyEqual(card->fontSize(), 18.0));
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), 18.0));

	card->setRect(QRectF(0.0, 0.0, 40.0, 20.0));
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), 18.0));

	card->setAutoFontSize(true);
	QVERIFY(card->autoFontSize());
	QVERIFY(fuzzyEqual(card->fontSize(), 12.0));
	QVERIFY(card->effectiveFontSize() <= 12.0);
}

void TestBoard::textStyleProperties() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 240.0, 120.0));
	card->setBold(true);
	card->setItalic(true);
	card->setStrikeOut(true);
	card->setHorizontalAlign(BoardTextAlign::Center);
	card->setVerticalAlign(BoardVerticalAlign::Bottom);
	QVERIFY(card->bold());
	QVERIFY(card->italic());
	QVERIFY(card->strikeOut());
	QVERIFY(card->font().bold());
	QVERIFY(card->font().italic());
	QVERIFY(card->font().strikeOut());
	QVERIFY(card->horizontalAlign() == BoardTextAlign::Center);
	QVERIFY(card->verticalAlign() == BoardVerticalAlign::Bottom);

	QVERIFY(!card->textColor().isValid());
	BoardTheme theme;
	const QColor automatic = card->resolvedTextColor(theme);
	QVERIFY(automatic.isValid());

	card->setTextColor(QColor(255, 0, 0));
	QCOMPARE(card->resolvedTextColor(theme), QColor(255, 0, 0));
}

void TestBoard::transparentBackground() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 240.0, 120.0));
	card->setBackground(Qt::transparent);
	QCOMPARE(card->background().alpha(), 0);
	QVERIFY(card->background().alpha() == 0);

	BoardHeaderCard* header = board.addHeaderCard(
		QRectF(0.0, 0.0, 200.0, 56.0));
	header->setBackground(QColor(0, 0, 0, 0));
	QCOMPARE(header->background().alpha(), 0);
}

void TestBoard::scaleModeDefaultsAndOverrides() {
	Board board;
	BoardTextCard* text = addTextCard(board, QRectF(0.0, 0.0, 240.0, 120.0));
	QVERIFY(text->scaleMode() == BoardScaleMode::PreserveAspect);
	text->setScaleMode(BoardScaleMode::Stretch);
	QVERIFY(text->scaleMode() == BoardScaleMode::Stretch);
	text->resetScaleMode();
	QVERIFY(text->scaleMode() == BoardScaleMode::PreserveAspect);

	BoardHeaderCard* header = board.addHeaderCard(
		QRectF(0.0, 0.0, 200.0, 56.0));
	QVERIFY(header->scaleMode() == BoardScaleMode::PreserveAspect);
	header->setScaleMode(BoardScaleMode::Stretch);
	QVERIFY(header->scaleMode() == BoardScaleMode::Stretch);
	header->resetScaleMode();
	QVERIFY(header->scaleMode() == BoardScaleMode::PreserveAspect);
}

void TestBoard::captionDoesNotGrowCard() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(100.0, 100.0, 200.0, 100.0));
	const QRectF original = card->rect();
	QVERIFY(card->captionRect().isEmpty());

	card->setCaption(QStringLiteral(
		"Очень длинная подпись карточки, которая не должна её растягивать"));
	QCOMPARE(card->rect(), original);

	const QRectF caption = card->captionRect();
	QVERIFY(!caption.isEmpty());
	QVERIFY(caption.width() <= original.width() + 0.001);
	QFont font;
	font.setPointSizeF(10.0);
	const QFontMetricsF metrics(font);
	QVERIFY(caption.height() < metrics.height() * 1.5);
	QVERIFY(card->visualBounds().bottom() > original.bottom());

	QVERIFY(card->hitTest(caption.center(), 0.0));
}

void TestBoard::captionPlacements() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(100.0, 100.0, 200.0, 100.0));
	card->setCaption(QStringLiteral("Подпись"));

	card->setCaptionPlacement(BoardCaptionPlacement::Above);
	QVERIFY(card->visualBounds().top() < card->rect().top());
	QVERIFY(card->captionRect().bottom() <= card->rect().top());

	card->setCaptionPlacement(BoardCaptionPlacement::Below);
	QVERIFY(card->visualBounds().bottom() > card->rect().bottom());
	QVERIFY(card->captionRect().top() >= card->rect().bottom());

	card->setCaptionPlacement(BoardCaptionPlacement::Inside);
	QCOMPARE(card->visualBounds(), card->rect());
	const QRectF inside = card->captionRect();
	QVERIFY(card->rect().contains(inside));
}

void TestBoard::textAutoFitAccountsForInsideCaption() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 200.0, 100.0),
		QStringLiteral("x"));
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), 12.0));
	const QRectF contentBefore = card->contentRect();

	card->setCaption(QStringLiteral("Заголовок"));
	card->setCaptionPlacement(BoardCaptionPlacement::Inside);
	card->setCaptionFontSize(70.0);

	QVERIFY(card->contentRect().top() > contentBefore.top());
	QVERIFY(card->contentRect().height() < contentBefore.height());
	// Внутренняя подпись уменьшает область, поэтому кэш авто-размера должен
	// пересчитаться, а не остаться равным 12.
	QVERIFY(card->effectiveFontSize() < 12.0);
}

void TestBoard::localLockGlyphAppearsOnItem() {
	BoardView view;
	view.resize(400, 300);
	view.setGridVisible(false);

	// Яркий цвет вместо светлого: пиксели глифа легко отделить от карточки.
	BoardTheme theme;
	theme.lockGlyph = QColor(255, 0, 255);
	theme.lockGlyphBackground = QColor(255, 0, 255);
	view.setTheme(theme);

	BoardTextCard* card = view.board()->addTextCard(
		QRectF(40.0, 40.0, 160.0, 90.0), QStringLiteral("x"));

	const auto glyphPixels = [&view]() {
		const QImage image = view.grab().toImage();
		int count = 0;
		for (int y = 0; y < image.height(); y++) {
			for (int x = 0; x < image.width(); x++) {
				const QColor color = image.pixelColor(x, y);
				if (color.red() > 150 && color.blue() > 150
					&& color.green() < 120) {
					count++;
				}
			}
		}
		return count;
	};

	QCOMPARE(glyphPixels(), 0);
	view.board()->setLocked(card, true);
	QVERIFY(card->locked());
	QVERIFY2(glyphPixels() > 0, "локальная блокировка не отметила элемент");
	// Чужой захват не даёт собственной блокировки и не рисует глиф.
	QVERIFY(card->locallyLocked());

	view.board()->setLocked(card, false);
	QVERIFY(!card->locked());
	QCOMPARE(glyphPixels(), 0);

	// Глиф — признак собственного лока, а не чужого захвата.
	card->setRemoteLocked(true);
	QCOMPARE(glyphPixels(), 0);
	card->setRemoteLocked(false);
}

void TestBoard::zOrderOperations() {
	Board board;
	BoardTextCard* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	BoardTextCard* second = addTextCard(board, QRectF(20.0, 20.0, 100.0, 100.0));
	BoardTextCard* third = addTextCard(board, QRectF(40.0, 40.0, 100.0, 100.0));

	QVERIFY(board.items()[0]->id() == first->id());
	QVERIFY(board.items()[2]->id() == third->id());
	QVERIFY(board.itemAt(QPointF(50.0, 50.0))->id() == third->id());

	board.bringToFront(first);
	QVERIFY(board.items()[2]->id() == first->id());
	QVERIFY(board.itemAt(QPointF(50.0, 50.0))->id() == first->id());

	board.sendToBack(first);
	QVERIFY(board.items()[0]->id() == first->id());

	board.bringForward(first);
	QVERIFY(board.items()[1]->id() == first->id());

	board.sendBackward(first);
	QVERIFY(board.items()[0]->id() == first->id());

	QVERIFY(board.itemAt(QPointF(50.0, 50.0)) != nullptr);
}

void TestBoard::boardOptions() {
	Board board;
	QVERIFY(board.gridVisible());
	QVERIFY(board.undoEnabled());
	QVERIFY(fuzzyEqual(board.gridSize(), 32.0));

	board.setGridVisible(false);
	QVERIFY(!board.gridVisible());

	board.setGridSize(1.0);
	QVERIFY(fuzzyEqual(board.gridSize(), 4.0));

	BoardOptions options = board.options();
	options.undoLimit = 0;
	board.setOptions(options);
	QVERIFY(board.options().undoLimit >= 1);
}

void TestBoard::selectionRules() {
	Board board;
	BoardTextCard* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	BoardTextCard* second = addTextCard(board, QRectF(200.0, 0.0, 100.0, 100.0));

	board.selectItem(first);
	QCOMPARE(board.selectedCount(), 1);
	QVERIFY(first->selected());

	board.selectItem(second, true);
	QCOMPARE(board.selectedCount(), 2);
	QVERIFY(second->selected());

	board.deselectItem(first);
	QCOMPARE(board.selectedCount(), 1);
	QVERIFY(second->selected());

	board.toggleSelected(second);
	QCOMPARE(board.selectedCount(), 0);

	board.selectAll();
	QCOMPARE(board.selectedCount(), 2);
	board.clearSelection();
	QCOMPARE(board.selectedCount(), 0);
}

void TestBoard::lockRemovesSelection() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	board.selectItem(card);
	QVERIFY(card->selected());

	board.setLocked(card, true);
	QVERIFY(card->locked());
	QVERIFY(!card->selected());
	QCOMPARE(board.selectedCount(), 0);

	board.selectItem(card);
	QCOMPARE(board.selectedCount(), 0);
	QVERIFY(board.itemAt(QPointF(50.0, 50.0)) == card);
	QVERIFY(board.selectableItemAt(QPointF(50.0, 50.0)) == nullptr);

	board.setLocked(card, false);
	board.selectItem(card);
	QCOMPARE(board.selectedCount(), 1);
}

void TestBoard::unlockClearsRemoteLock() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	card->setRemoteLocked(true);
	QVERIFY(card->remoteLocked());
	QVERIFY(card->locked());

	board.selectItem(card);
	QCOMPARE(board.selectedCount(), 0);
	QVERIFY(board.selectableItemAt(QPointF(50.0, 50.0)) == nullptr);

	// «Разблокировать» в меню и unlockOfflineBoard зовут именно Board::setLocked.
	// Сетевой флаг снимается вместе с собственным, иначе элемент остаётся
	// залоченным навсегда: коллаборационный слой вернёт флаг, если захват жив.
	board.setLocked(card, false);
	QVERIFY(!card->remoteLocked());
	QVERIFY(!card->locked());

	board.selectItem(card);
	QCOMPARE(board.selectedCount(), 1);
	QVERIFY(card->selected());
}

void TestBoard::remoteLockClearsSelection() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	board.selectItem(card);
	QVERIFY(card->selected());

	card->setRemoteLocked(true);
	QVERIFY(card->remoteLocked());
	QVERIFY(!card->selected());
	QCOMPARE(board.selectedCount(), 0);
}

void TestBoard::rubberBandModelOnlyFullyEnclosed() {
	Board board;
	BoardTextCard* inside = addTextCard(board,
		QRectF(20.0, 20.0, 80.0, 60.0));
	BoardTextCard* partly = addTextCard(board,
		QRectF(80.0, 20.0, 80.0, 60.0));

	const QList<BoardItem*> enclosed = board.itemsInRect(
		QRectF(0.0, 0.0, 110.0, 100.0));
	QCOMPARE(enclosed.size(), 1);
	QVERIFY(enclosed.first() == inside);
	QVERIFY(enclosed.first() != partly);
}

void TestBoard::copyPastePreservesSelectionAndConnections() {
	Board board;
	BoardTextCard* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 80.0));
	BoardTextCard* second = addTextCard(board,
		QRectF(200.0, 0.0, 100.0, 80.0));
	board.connectCards(first, BoardCardHandle::RightConnection,
		second, BoardCardHandle::LeftConnection);
	QCOMPARE(board.connections().size(), 1);

	QVERIFY(!board.canPaste());
	board.selectOnly(QList<BoardItem*>{ first, second });
	board.copySelection();
	QVERIFY(board.canPaste());

	QVERIFY(board.paste());
	QCOMPARE(board.itemCount(), 4);
	QCOMPARE(board.selectedCount(), 2);
	QCOMPARE(board.connections().size(), 2);

	QSet<QString> ids;
	for (const auto& item : board.items()) {
		QVERIFY(!ids.contains(item->id()));
		ids.insert(item->id());
	}

	const QList<BoardItem*> pasted = board.selectedItems();
	for (auto* item : pasted) {
		QVERIFY(item->id() != first->id());
		QVERIFY(item->id() != second->id());
	}
	QVERIFY(board.connections().last().fromCardId != first->id());

	QVERIFY(board.paste());
	QCOMPARE(board.itemCount(), 6);
}

void TestBoard::undoRedoRestoresContent() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 240.0, 120.0),
		QStringLiteral("начало"));
	const QString id = card->id();
	QCOMPARE(board.itemCount(), 1);
	QVERIFY(board.canUndo());

	card->setText(QStringLiteral("изменено"));
	QVERIFY(dynamic_cast<BoardTextCard*>(board.itemById(id))->text()
		== QStringLiteral("изменено"));

	board.undo();
	QCOMPARE(board.itemCount(), 1);
	auto* restored = dynamic_cast<BoardTextCard*>(board.itemById(id));
	QVERIFY(restored != nullptr);
	QCOMPARE(restored->text(), QStringLiteral("начало"));
	QVERIFY(board.canRedo());

	board.redo();
	auto* redone = dynamic_cast<BoardTextCard*>(board.itemById(id));
	QVERIFY(redone != nullptr);
	QCOMPARE(redone->text(), QStringLiteral("изменено"));

	board.undo();
	board.undo();
	QCOMPARE(board.itemCount(), 0);
	QVERIFY(board.canRedo());
}

void TestBoard::undoDisabledByOption() {
	Board board;
	board.setUndoEnabled(false);
	QVERIFY(!board.undoEnabled());
	addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	QVERIFY(!board.canUndo());
	QVERIFY(!board.canRedo());
	board.undo();
	QCOMPARE(board.itemCount(), 1);

	board.setUndoEnabled(true);
	QVERIFY(board.undoEnabled());
	QVERIFY(!board.canUndo());
	addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	QVERIFY(board.canUndo());
}

void TestBoard::undoRestoresLockAndZOrder() {
	Board board;
	BoardTextCard* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0));
	BoardTextCard* second = addTextCard(board,
		QRectF(200.0, 0.0, 100.0, 100.0));
	const QString firstId = first->id();
	const QString secondId = second->id();

	board.bringToFront(first);
	QVERIFY(board.items().back()->id() == firstId);
	board.undo();
	QVERIFY(board.items().front()->id() == firstId);

	auto* restored = dynamic_cast<BoardTextCard*>(board.itemById(firstId));
	QVERIFY(restored != nullptr);
	board.setLocked(restored, true);
	QVERIFY(restored->locked());
	board.undo();
	restored = dynamic_cast<BoardTextCard*>(board.itemById(firstId));
	QVERIFY(restored != nullptr);
	QVERIFY(!restored->locked());

	second = dynamic_cast<BoardTextCard*>(board.itemById(secondId));
	QVERIFY(second != nullptr);
	board.connectCards(restored, BoardCardHandle::RightConnection,
		second, BoardCardHandle::LeftConnection);
	QCOMPARE(board.connections().size(), 1);
	board.undo();
	QVERIFY(board.connections().isEmpty());
}

void TestBoard::abortBatchRollsBack() {
	Board board;
	BoardTextCard* card = addTextCard(board, QRectF(0.0, 0.0, 100.0, 100.0),
		QStringLiteral("до"));
	const QString id = card->id();

	board.beginBatch();
	card->setText(QStringLiteral("после"));
	card->moveBy(QPointF(50.0, 50.0));
	QVERIFY(dynamic_cast<BoardTextCard*>(board.itemById(id))->text()
		== QStringLiteral("после"));
	board.abortBatch();

	auto* restored = dynamic_cast<BoardTextCard*>(board.itemById(id));
	QVERIFY(restored != nullptr);
	QCOMPARE(restored->text(), QStringLiteral("до"));
	QCOMPARE(restored->rect(), QRectF(0.0, 0.0, 100.0, 100.0));
}

void TestBoard::connectionsFollowCards() {
	Board board;
	BoardTextCard* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 80.0));
	BoardTextCard* second = addTextCard(board,
		QRectF(300.0, 0.0, 100.0, 80.0));

	const QString connectionId = board.connectCards(first,
		BoardCardHandle::RightConnection, second,
		BoardCardHandle::LeftConnection);
	QVERIFY(!connectionId.isEmpty());
	QCOMPARE(board.connections().size(), 1);

	BoardConnection connection = board.connections().first();
	QCOMPARE(board.connectionStart(connection), QPointF(100.0, 40.0));
	QCOMPARE(board.connectionEnd(connection), QPointF(300.0, 40.0));

	second->moveBy(QPointF(50.0, 20.0));
	QCOMPARE(board.connectionEnd(connection), QPointF(350.0, 60.0));

	QVERIFY(board.removeConnection(connectionId));
	QVERIFY(board.connections().isEmpty());

	QVERIFY(board.connectCards(first, BoardCardHandle::RightConnection,
		first, BoardCardHandle::LeftConnection).isEmpty());
}

void TestBoard::removingCardRemovesConnections() {
	Board board;
	BoardTextCard* first = addTextCard(board, QRectF(0.0, 0.0, 100.0, 80.0));
	BoardTextCard* second = addTextCard(board,
		QRectF(300.0, 0.0, 100.0, 80.0));
	board.connectCards(first, BoardCardHandle::RightConnection,
		second, BoardCardHandle::LeftConnection);
	QCOMPARE(board.connections().size(), 1);

	QVERIFY(board.removeItem(second));
	QCOMPARE(board.itemCount(), 1);
	QVERIFY(board.connections().isEmpty());
}

void TestBoard::lineProperties() {
	Board board;
	BoardLine* line = board.addLine(QPointF(10.0, 20.0), QPointF(110.0, 20.0));
	QVERIFY(line != nullptr);
	QVERIFY(line->kind() == BoardItem::Kind::Line);
	QVERIFY(board.itemAt(QPointF(60.0, 21.0)) == line);
	QVERIFY(board.itemAt(QPointF(60.0, 60.0)) == nullptr);

	line->moveBy(QPointF(5.0, 5.0));
	QCOMPARE(line->start(), QPointF(15.0, 25.0));
	QCOMPARE(line->end(), QPointF(115.0, 25.0));

	line->setWidth(4.0);
	line->setColor(QColor(255, 0, 0));
	line->setLineStyle(BoardLineStyle::Dashed);
	line->setStartPointStyle(BoardLinePointStyle::Dot);
	line->setEndPointStyle(BoardLinePointStyle::Diamond);
	QVERIFY(fuzzyEqual(line->width(), 4.0));
	QCOMPARE(line->color(), QColor(255, 0, 0));
	QCOMPARE(line->lineStyle(), BoardLineStyle::Dashed);
	QCOMPARE(line->startPointStyle(), BoardLinePointStyle::Dot);
	QCOMPARE(line->endPointStyle(), BoardLinePointStyle::Diamond);

	auto json = line->toJson();
	BoardLine restored;
	QString error;
	QVERIFY2(restored.fromJson(json, &error), qPrintable(error));
	QCOMPARE(restored.lineStyle(), BoardLineStyle::Dashed);
	QCOMPARE(restored.startPointStyle(), BoardLinePointStyle::Dot);
	QCOMPARE(restored.endPointStyle(), BoardLinePointStyle::Diamond);

	auto clone = line->clone();
	QVERIFY(clone != nullptr);
	QVERIFY(clone->id() == line->id());
}

void TestBoard::serializationRoundTrip() {
	Board source;
	auto* text = source.addTextCard(QRectF(10.0, 20.0, 210.0, 90.0),
		QStringLiteral("карточка\nв две строки"));
	text->setCaption(QStringLiteral("подпись"));
	text->setCaptionPlacement(BoardCaptionPlacement::Inside);
	text->setBold(true);
	text->setItalic(true);
	text->setHorizontalAlign(BoardTextAlign::Center);
	text->setVerticalAlign(BoardVerticalAlign::Middle);
	text->setBackground(QColor(10, 20, 30, 128));

	auto* header = source.addHeaderCard(QRectF(300.0, 40.0, 260.0, 56.0),
		QStringLiteral("Раздел"));
	header->setContent(QStringLiteral("{\"a\":1}"),
		{ QStringLiteral("application/json") });
	header->setLocked(true);

	auto* line = source.addLine(QPointF(20.0, 300.0), QPointF(220.0, 340.0));
	line->setColor(QColor(200, 100, 50));
	line->setWidth(4.0);

	QVERIFY(source.connectCards(text, BoardCardHandle::RightConnection,
		header, BoardCardHandle::LeftConnection) != nullptr);
	source.setGridVisible(false);
	source.setGridSize(48.0);
	BoardOptions options = source.options();
	options.undoLimit = 7;
	source.setOptions(options);
	source.setUndoEnabled(false);

	const QJsonObject json = source.toJson();
	Board restored;
	QString error;
	QVERIFY2(restored.fromJson(json, &error), qPrintable(error));
	QCOMPARE(restored.itemCount(), 3);
	QCOMPARE(restored.connections().size(), 1);
	QCOMPARE(restored.toJson(), json);
	QVERIFY(!restored.canUndo());
	QVERIFY(!restored.canRedo());

	auto* restoredText = dynamic_cast<BoardTextCard*>(
		restored.itemById(text->id()));
	QVERIFY(restoredText != nullptr);
	QCOMPARE(restoredText->text(), text->text());
	QCOMPARE(restoredText->caption(), QStringLiteral("подпись"));
	QVERIFY(restoredText->captionPlacement() == BoardCaptionPlacement::Inside);
	QVERIFY(restoredText->bold());
	QVERIFY(restoredText->italic());
	QVERIFY(restoredText->horizontalAlign() == BoardTextAlign::Center);
	QVERIFY(restoredText->verticalAlign() == BoardVerticalAlign::Middle);
	QCOMPARE(restoredText->background(), QColor(10, 20, 30, 128));

	auto* restoredHeader = dynamic_cast<BoardHeaderCard*>(
		restored.itemById(header->id()));
	QVERIFY(restoredHeader != nullptr);
	QVERIFY(restoredHeader->locked());
	QCOMPARE(restoredHeader->title(), header->title());
	QCOMPARE(restoredHeader->content(), header->content());
	QCOMPARE(restoredHeader->contentMimeTypes(), header->contentMimeTypes());
	QCOMPARE(restoredHeader->contentType(), header->contentType());

	auto* restoredLine = dynamic_cast<BoardLine*>(restored.itemById(line->id()));
	QVERIFY(restoredLine != nullptr);
	QCOMPARE(restoredLine->start(), line->start());
	QCOMPARE(restoredLine->end(), line->end());
	QCOMPARE(restoredLine->color(), line->color());
	QVERIFY(fuzzyEqual(restoredLine->width(), line->width()));

	const auto& connection = restored.connections().first();
	QCOMPARE(connection.fromCardId, text->id());
	QCOMPARE(connection.toCardId, header->id());
	QVERIFY(connection.fromHandle == BoardCardHandle::RightConnection);
	QVERIFY(connection.toHandle == BoardCardHandle::LeftConnection);
	QVERIFY(!restored.gridVisible());
	QVERIFY(fuzzyEqual(restored.gridSize(), 48.0));
	QCOMPARE(restored.options().undoLimit, 7);
	QVERIFY(!restored.undoEnabled());
}

void TestBoard::serializationRejectsBrokenData() {
	Board board;
	auto* card = addTextCard(board, QRectF(0.0, 0.0, 100.0, 60.0));
	QVERIFY(card != nullptr);
	const QJsonObject before = board.toJson();

	QJsonObject broken = before;
	QJsonArray items;
	QJsonObject invalid;
	invalid.insert(QStringLiteral("kind"), QStringLiteral("text"));
	items.append(invalid);
	broken.insert(QStringLiteral("items"), items);

	QString error;
	QVERIFY(!board.fromJson(broken, &error));
	QVERIFY(!error.isEmpty());
	QCOMPARE(board.itemCount(), 1);
	QCOMPARE(board.toJson(), before);
}

void TestBoard::restoredBoardKeepsItemCallbacks() {
	Board source;
	auto* card = source.addTextCard(QRectF(10.0, 20.0, 200.0, 80.0),
		QStringLiteral("карточка"));
	auto* line = source.addLine(QPointF(0.0, 0.0), QPointF(100.0, 0.0));
	const QString cardId = card->id();
	const QString lineId = line->id();
	const QJsonObject json = source.toJson();

	const auto loadBoard = [&json](Board* target, QString* error) {
		return target->fromJson(json, error);
	};

	// Правка карточки после загрузки должна сообщать об изменении: документ
	// доски собирает сетевые операции и undo именно по этому сигналу.
	{
		Board board;
		QString error;
		QVERIFY2(loadBoard(&board, &error), qPrintable(error));
		auto* restored = dynamic_cast<BoardTextCard*>(board.itemById(cardId));
		QVERIFY(restored != nullptr);

		QSignalSpy spy(&board, &Board::changed);
		restored->setText(QStringLiteral("новый текст"));
		QVERIFY2(spy.count() > 0, "изменение карточки после загрузки не замечено");
		QVERIFY(board.canUndo());
		board.undo();
		restored = dynamic_cast<BoardTextCard*>(board.itemById(cardId));
		QVERIFY(restored != nullptr);
		QCOMPARE(restored->text(), QStringLiteral("карточка"));
	}

	// Перемещение выделения: ровно этот путь зовёт протяжка мышью.
	{
		Board board;
		QString error;
		QVERIFY2(loadBoard(&board, &error), qPrintable(error));
		auto* restored = dynamic_cast<BoardTextCard*>(board.itemById(cardId));
		QVERIFY(restored != nullptr);
		board.selectOnly(QList<BoardItem*>{ restored });

		QSignalSpy spy(&board, &Board::changed);
		board.moveSelection(QPointF(30.0, 40.0));
		QCOMPARE(restored->rect(), QRectF(40.0, 60.0, 200.0, 80.0));
		QVERIFY2(spy.count() > 0, "перемещение после загрузки не замечено");
	}

	// Линия двигается через setStart/setEnd, а не через rect.
	{
		Board board;
		QString error;
		QVERIFY2(loadBoard(&board, &error), qPrintable(error));
		auto* restored = dynamic_cast<BoardLine*>(board.itemById(lineId));
		QVERIFY(restored != nullptr);

		QSignalSpy spy(&board, &Board::changed);
		restored->moveBy(QPointF(5.0, 5.0));
		QCOMPARE(restored->start(), QPointF(5.0, 5.0));
		QCOMPARE(restored->end(), QPointF(105.0, 5.0));
		QVERIFY2(spy.count() > 0, "перемещение линии после загрузки не замечено");
	}
}

void TestBoard::themeLoadsFromFile() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	const QString path = directory.filePath(QStringLiteral("board.yaml"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
	file.write(R"(board:
  background: "#010203"
  grid: "#040506"
  selection: "#070809"
  remoteLock: "#0d0e0f"
  cardBackground: "#0a0b0c"
  shadow: "#000000"
  shadowAlpha: 12
  rubberBandFill: "#112233"
  rubberBandAlpha: 34
)");
	file.close();

	const BoardTheme theme = BoardTheme::loadFromFile(path);
	QCOMPARE(theme.background, QColor(1, 2, 3));
	QCOMPARE(theme.grid, QColor(4, 5, 6));
	QCOMPARE(theme.selection, QColor(7, 8, 9));
	QCOMPARE(theme.remoteLock, QColor(13, 14, 15));
	QCOMPARE(theme.cardBackground, QColor(10, 11, 12));
	QCOMPARE(theme.shadow.alpha(), 12);
	QCOMPARE(theme.rubberBandFill, QColor(17, 34, 51, 34));
}

void TestBoard::viewClickSelectsAndDeselects() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 120.0, 80.0));

	const QPointF center = view.toScreen(QPointF(160.0, 140.0));
	clickWidget(&view, center);
	QVERIFY(card->selected());

	clickWidget(&view, center);
	QVERIFY(!card->selected());
}

void TestBoard::viewCtrlClickTogglesSelection() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* first = view.board()->addTextCard(
		QRectF(100.0, 100.0, 100.0, 80.0));
	BoardTextCard* second = view.board()->addTextCard(
		QRectF(300.0, 100.0, 100.0, 80.0));

	clickWidget(&view, view.toScreen(QPointF(150.0, 140.0)));
	QVERIFY(first->selected());

	clickWidget(&view, view.toScreen(QPointF(350.0, 140.0)),
		Qt::ControlModifier);
	QVERIFY(first->selected());
	QVERIFY(second->selected());
	QCOMPARE(view.board()->selectedCount(), 2);

	clickWidget(&view, view.toScreen(QPointF(350.0, 140.0)),
		Qt::ControlModifier);
	QVERIFY(first->selected());
	QVERIFY(!second->selected());
	QCOMPARE(view.board()->selectedCount(), 1);
}

void TestBoard::viewCtrlDoubleClickKeepsGroupSelection() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* first = view.board()->addTextCard(
		QRectF(100.0, 100.0, 120.0, 80.0));
	BoardTextCard* second = view.board()->addTextCard(
		QRectF(300.0, 100.0, 120.0, 80.0));
	view.board()->selectOnly(QList<BoardItem*>{ first, second });

	sendMouseEvent(&view, QEvent::MouseButtonDblClick,
		view.toScreen(QPointF(150.0, 140.0)), Qt::LeftButton,
		Qt::LeftButton, Qt::ControlModifier);
	// Второй клик переключает только объект под курсором, остальная группа
	// остаётся выделенной.
	QVERIFY(second->selected());
}

void TestBoard::viewClickOnLockedDoesNothing() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 100.0, 80.0));
	BoardTextCard* other = view.board()->addTextCard(
		QRectF(300.0, 100.0, 100.0, 80.0));
	view.board()->setLocked(card, true);
	view.board()->selectOnly(QList<BoardItem*>{ other });

	clickWidget(&view, view.toScreen(QPointF(150.0, 140.0)));
	QVERIFY(!card->selected());
	QVERIFY(other->selected());
	QCOMPARE(view.board()->selectedCount(), 1);
}

void TestBoard::viewDragMovesCard() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 120.0, 80.0));

	dragWidget(&view, view.toScreen(QPointF(150.0, 140.0)),
		view.toScreen(QPointF(250.0, 190.0)));
	QVERIFY(card->selected());
	QVERIFY(fuzzyEqual(card->rect().left(), 200.0, 0.5));
	QVERIFY(fuzzyEqual(card->rect().top(), 150.0, 0.5));
	QVERIFY(view.board()->canUndo());
}

void TestBoard::viewDragUpdatesBeforeRelease() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 120.0, 80.0));

	const QPointF from = view.toScreen(QPointF(150.0, 140.0));
	const QPointF to = view.toScreen(QPointF(250.0, 190.0));
	sendMouseEvent(&view, QEvent::MouseButtonPress, from,
		Qt::LeftButton, Qt::LeftButton);
	sendMouseEvent(&view, QEvent::MouseMove, to,
		Qt::NoButton, Qt::LeftButton);
	QCoreApplication::processEvents();

	// Позиция должна обновиться уже во время протяжки, не только после
	// отпускания кнопки.
	QVERIFY(fuzzyEqual(card->rect().left(), 200.0, 0.5));
	QVERIFY(fuzzyEqual(card->rect().top(), 150.0, 0.5));
	sendMouseEvent(&view, QEvent::MouseButtonRelease, to,
		Qt::LeftButton, Qt::NoButton);
}

void TestBoard::viewDragMovesLine() {
	BoardView view;
	view.resize(800, 600);
	BoardLine* line = view.board()->addLine(QPointF(100.0, 200.0),
		QPointF(300.0, 200.0));

	dragWidget(&view, view.toScreen(QPointF(200.0, 200.0)),
		view.toScreen(QPointF(250.0, 250.0)));
	QVERIFY(line->selected());
	QCOMPARE(line->start(), QPointF(150.0, 250.0));
	QCOMPARE(line->end(), QPointF(350.0, 250.0));
}

void TestBoard::viewDragMovesLinePoint() {
	BoardView view;
	view.resize(800, 600);
	BoardLine* line = view.board()->addLine(QPointF(100.0, 200.0),
		QPointF(300.0, 200.0));
	clickWidget(&view, view.toScreen(QPointF(200.0, 200.0)));
	QVERIFY(line->selected());

	dragWidget(&view, view.toScreen(QPointF(100.0, 200.0)),
		view.toScreen(QPointF(80.0, 180.0)));
	QCOMPARE(line->start(), QPointF(80.0, 180.0));
	QCOMPARE(line->end(), QPointF(300.0, 200.0));
}

void TestBoard::viewRubberBandSelectsFullyEnclosed() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* inside = view.board()->addTextCard(
		QRectF(50.0, 50.0, 100.0, 80.0));
	BoardTextCard* partly = view.board()->addTextCard(
		QRectF(300.0, 50.0, 100.0, 80.0));

	dragWidget(&view, view.toScreen(QPointF(20.0, 20.0)),
		view.toScreen(QPointF(200.0, 200.0)));
	QVERIFY(inside->selected());
	QVERIFY(!partly->selected());
	QCOMPARE(view.board()->selectedCount(), 1);
}

void TestBoard::viewWheelZooms() {
	BoardView view;
	view.resize(800, 600);
	QVERIFY(fuzzyEqual(view.zoom(), 1.0));

	const QPointF anchorScreen(200.0, 200.0);
	const QPointF anchorBoard = view.toBoard(anchorScreen);
	sendWheelEvent(&view, anchorScreen, 120);
	QVERIFY(view.zoom() > 1.0);
	QVERIFY(fuzzyEqual(view.toBoard(anchorScreen).x(), anchorBoard.x(), 0.01));
	QVERIFY(fuzzyEqual(view.toBoard(anchorScreen).y(), anchorBoard.y(), 0.01));

	const qreal zoomed = view.zoom();
	sendWheelEvent(&view, anchorScreen, -120);
	QVERIFY(view.zoom() < zoomed);
}

void TestBoard::viewRightDragPans() {
	BoardView view;
	view.resize(800, 600);
	const QPointF before = view.toScreen(QPointF(0.0, 0.0));

	sendMouseEvent(&view, QEvent::MouseButtonPress, QPointF(100.0, 100.0),
		Qt::RightButton, Qt::RightButton);
	sendMouseEvent(&view, QEvent::MouseMove, QPointF(150.0, 120.0),
		Qt::NoButton, Qt::RightButton);
	sendMouseEvent(&view, QEvent::MouseButtonRelease, QPointF(150.0, 120.0),
		Qt::RightButton, Qt::NoButton);

	const QPointF after = view.toScreen(QPointF(0.0, 0.0));
	QVERIFY(fuzzyEqual(after.x() - before.x(), 50.0, 0.5));
	QVERIFY(fuzzyEqual(after.y() - before.y(), 20.0, 0.5));
}

void TestBoard::viewRightDragGlides() {
	BoardView view;
	view.resize(800, 600);

	sendMouseEvent(&view, QEvent::MouseButtonPress, QPointF(100.0, 100.0),
		Qt::RightButton, Qt::RightButton);
	QTest::qWait(10);
	sendMouseEvent(&view, QEvent::MouseMove, QPointF(150.0, 120.0),
		Qt::NoButton, Qt::RightButton);
	sendMouseEvent(&view, QEvent::MouseButtonRelease, QPointF(150.0, 120.0),
		Qt::RightButton, Qt::NoButton);

	const QPointF immediate = view.toScreen(QPointF(0.0, 0.0));
	bool moved = false;
	for (int attempt = 0; attempt < 20 && !moved; attempt++) {
		QTest::qWait(10);
		moved = view.toScreen(QPointF(0.0, 0.0)) != immediate;
	}
	QVERIFY(moved);
}

void TestBoard::viewCornerScalingPreservesAspect() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 160.0, 80.0));
	card->setFontSize(20.0);
	card->setBold(true);
	card->setHorizontalAlign(BoardTextAlign::Right);

	clickWidget(&view, view.toScreen(QPointF(180.0, 140.0)));
	QVERIFY(card->selected());

	dragWidget(&view, view.toScreen(QPointF(260.0, 180.0)),
		view.toScreen(QPointF(340.0, 260.0)));
	QVERIFY(card->rect().width() > 160.0);
	QVERIFY(card->rect().height() > 80.0);
	QVERIFY(fuzzyEqual(card->rect().width() / card->rect().height(),
		2.0, 0.01));
	QVERIFY(fuzzyEqual(card->effectiveFontSize(), 20.0));
	QVERIFY(card->bold());
	QVERIFY(card->horizontalAlign() == BoardTextAlign::Right);
}

void TestBoard::viewCornerScalingStretch() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 160.0, 80.0));
	card->setScaleMode(BoardScaleMode::Stretch);

	clickWidget(&view, view.toScreen(QPointF(180.0, 140.0)));
	dragWidget(&view, view.toScreen(QPointF(260.0, 180.0)),
		view.toScreen(QPointF(340.0, 200.0)));

	QVERIFY(fuzzyEqual(card->rect().width(), 240.0, 0.5));
	QVERIFY(fuzzyEqual(card->rect().height(), 100.0, 0.5));
}

void TestBoard::viewHeaderResizeKeepsHeight() {
	BoardView view;
	view.resize(800, 600);
	BoardHeaderCard* header = view.board()->addHeaderCard(
		QRectF(100.0, 100.0, 260.0, 56.0), QStringLiteral("Раздел"));
	const QRectF original = header->rect();

	clickWidget(&view, view.toScreen(original.center()));
	QVERIFY(header->selected());
	dragWidget(&view, view.toScreen(original.bottomRight()),
		view.toScreen(original.bottomRight() + QPointF(80.0, 50.0)));

	QVERIFY(fuzzyEqual(header->rect().height(), original.height()));
	QVERIFY(fuzzyEqual(header->rect().y(), original.y()));
	QVERIFY(fuzzyEqual(header->rect().width(), original.width() + 80.0, 0.5));
}

void TestBoard::viewHeaderContentButtonSignal() {
	qRegisterMetaType<BoardHeaderCard*>("BoardHeaderCard*");
	BoardView view;
	view.resize(800, 600);
	BoardHeaderCard* header = view.board()->addHeaderCard(
		QRectF(100.0, 100.0, 260.0, 56.0), QStringLiteral("Раздел"));
	QSignalSpy spy(&view, &BoardView::contentRequested);
	const QPointF button = view.toScreen(header->contentButtonRect().center());
	clickWidget(&view, button);
	QCOMPARE(spy.count(), 1);
	QCOMPARE(spy.takeFirst().at(0).value<BoardHeaderCard*>(), header);
}

void TestBoard::viewHeaderDoubleClickEditsTitle() {
	BoardView view;
	view.resize(800, 600);
	BoardHeaderCard* header = view.board()->addHeaderCard(
		QRectF(100.0, 100.0, 260.0, 56.0), QStringLiteral("Старый"));
	sendMouseEvent(&view, QEvent::MouseButtonDblClick,
		view.toScreen(header->titleRect().center()), Qt::LeftButton,
		Qt::LeftButton);
	auto* edit = view.findChild<QLineEdit*>(
		QStringLiteral("BoardHeaderTitleEditor"));
	QVERIFY(edit != nullptr);
	QPointer<QLineEdit> guard(edit);
	edit->setText(QStringLiteral("Новый"));
	QTest::keyClick(edit, Qt::Key_Return);
	QCOMPARE(header->title(), QStringLiteral("Новый"));
	QVERIFY(!edit->isVisible());
}

void TestBoard::viewConnectionClickSelects() {
	BoardView view;
	view.resize(900, 600);
	BoardTextCard* first = view.board()->addTextCard(
		QRectF(100.0, 100.0, 100.0, 80.0));
	BoardTextCard* second = view.board()->addTextCard(
		QRectF(400.0, 100.0, 100.0, 80.0));
	const QString id = view.board()->connectCards(first,
		BoardCardHandle::RightConnection, second,
		BoardCardHandle::LeftConnection);
	QVERIFY(!id.isEmpty());

	const QPointF middle = (first->connectionPoint(
		BoardCardHandle::RightConnection) + second->connectionPoint(
			BoardCardHandle::LeftConnection)) / 2.0;
	clickWidget(&view, view.toScreen(middle));
	QCOMPARE(view.board()->selectedConnectionId(), id);
	QCOMPARE(view.board()->selectedCount(), 0);
}

void TestBoard::viewConnectionPaintsAfterPan() {
	BoardView view;
	view.resize(500, 400);
	BoardTextCard* first = view.board()->addTextCard(
		QRectF(100.0, 100.0, 100.0, 60.0));
	BoardTextCard* second = view.board()->addTextCard(
		QRectF(300.0, 100.0, 100.0, 60.0));
	QVERIFY(!view.board()->connectCards(first,
		BoardCardHandle::RightConnection, second,
		BoardCardHandle::LeftConnection).isEmpty());

	view.centerOn(QPointF(250.0, 130.0));
	const QPoint screenMiddle = view.toScreen(QPointF(250.0, 130.0)).toPoint();
	const QImage image = view.grab().toImage();
	const qreal devicePixelRatio = image.devicePixelRatio();
	const QPoint physicalMiddle(qRound(screenMiddle.x() * devicePixelRatio),
		qRound(screenMiddle.y() * devicePixelRatio));
	int brightPixels = 0;
	for (int y = physicalMiddle.y() - 3; y <= physicalMiddle.y() + 3; y++) {
		for (int x = physicalMiddle.x() - 3; x <= physicalMiddle.x() + 3; x++) {
			if (!image.rect().contains(x, y)) {
				continue;
			}
			if (image.pixelColor(x, y).lightness() > 80) {
				brightPixels++;
			}
		}
	}
	QVERIFY2(brightPixels > 0, "connection is not painted at its board position");
}

void TestBoard::viewConnectionNeedsTarget() {
	BoardView view;
	view.resize(900, 600);
	BoardTextCard* first = view.board()->addTextCard(
		QRectF(100.0, 100.0, 100.0, 80.0));
	BoardTextCard* second = view.board()->addTextCard(
		QRectF(400.0, 100.0, 100.0, 80.0));

	clickWidget(&view, view.toScreen(QPointF(150.0, 140.0)));
	QVERIFY(first->selected());

	// Тянем от правой точки соединения первой карточки в пустоту.
	dragWidget(&view, view.toScreen(QPointF(200.0, 140.0)),
		view.toScreen(QPointF(650.0, 400.0)));
	QVERIFY(view.board()->connections().isEmpty());

	// Тянем до левой точки соединения второй карточки.
	dragWidget(&view, view.toScreen(QPointF(200.0, 140.0)),
		view.toScreen(QPointF(400.0, 140.0)));
	QCOMPARE(view.board()->connections().size(), 1);
	QCOMPARE(view.board()->connections().first().fromCardId, first->id());
	QCOMPARE(view.board()->connections().first().toCardId, second->id());
}

void TestBoard::viewEditingCommitsText() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 200.0, 100.0), QStringLiteral("старое"));
	view.board()->selectOnly(QList<BoardItem*>{ card });

	view.beginEditing(card);
	QVERIFY(view.isEditing());
	auto* editor = view.findChild<QTextEdit*>();
	QVERIFY(editor != nullptr);

	editor->setPlainText(QStringLiteral("новое"));
	view.commitEditing();
	QVERIFY(!view.isEditing());
	QCOMPARE(card->text(), QStringLiteral("новое"));
}

void TestBoard::viewEditingCancelRestoresText() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 200.0, 100.0), QStringLiteral("старое"));
	const QString id = card->id();
	view.board()->selectOnly(QList<BoardItem*>{ card });

	view.beginEditing(card);
	auto* editor = view.findChild<QTextEdit*>();
	QVERIFY(editor != nullptr);
	editor->setPlainText(QStringLiteral("новое"));
	QCOMPARE(card->text(), QStringLiteral("новое"));

	view.cancelEditing();
	QVERIFY(!view.isEditing());
	auto* restored = dynamic_cast<BoardTextCard*>(view.board()->itemById(id));
	QVERIFY(restored != nullptr);
	QCOMPARE(restored->text(), QStringLiteral("старое"));
}

void TestBoard::viewEditingShrinksAutoFont() {
	BoardView view;
	view.resize(800, 600);
	BoardTextCard* card = view.board()->addTextCard(
		QRectF(100.0, 100.0, 120.0, 50.0), QStringLiteral("x"));
	view.board()->selectOnly(QList<BoardItem*>{ card });

	view.beginEditing(card);
	auto* editor = view.findChild<QTextEdit*>();
	QVERIFY(editor != nullptr);
	editor->setPlainText(longText());
	QVERIFY(card->effectiveFontSize() < 12.0);

	view.commitEditing();
	QVERIFY(!view.isEditing());
	QCOMPARE(card->text(), longText());
}

void TestBoard::viewPaintsRemoteLockFrame() {
	BoardView view;
	view.resize(400, 300);
	view.setGridVisible(false);

	// Яркий цвет вместо серого: пиксели рамки легко отличить от оформления.
	BoardTheme theme;
	theme.remoteLock = QColor(255, 0, 255);
	view.setTheme(theme);

	BoardTextCard* card = view.board()->addTextCard(
		QRectF(40.0, 40.0, 160.0, 90.0), QStringLiteral("x"));

	const auto remoteLockPixels = [&view]() {
		const QImage image = view.grab().toImage();
		int count = 0;
		for (int y = 0; y < image.height(); y++) {
			for (int x = 0; x < image.width(); x++) {
				const QColor color = image.pixelColor(x, y);
				if (color.red() > 150 && color.blue() > 150
					&& color.green() < 120) {
					count++;
				}
			}
		}
		return count;
	};

	QCOMPARE(remoteLockPixels(), 0);
	card->setRemoteLocked(true);
	QVERIFY(remoteLockPixels() > 0);
	// Рамка рисуется только для чужого захвата: элемент не выделен и не
	// подсвечен синим, поэтому серая обводка не перекрыта.
	QVERIFY(!card->selected());
}

void TestBoard::viewPaintsWithoutCrash() {
	BoardView view;
	view.resize(800, 600);
	Board* board = view.board();

	BoardTextCard* text = board->addTextCard(QRectF(50.0, 50.0, 220.0, 110.0),
		longText());
	text->setCaption(QStringLiteral("Подпись карточки"));
	text->setCaptionPlacement(BoardCaptionPlacement::Above);
	text->setBold(true);
	text->setHorizontalAlign(BoardTextAlign::Center);

	BoardHeaderCard* header = board->addHeaderCard(
		QRectF(320.0, 60.0, 240.0, 56.0), QStringLiteral("Раздел"));
	header->setContent(QStringLiteral("# markdown"),
		{ QStringLiteral("text/markdown") });

	BoardLine* line = board->addLine(QPointF(50.0, 300.0),
		QPointF(400.0, 360.0));
	board->selectOnly(QList<BoardItem*>{ text, header, line });
	board->connectCards(text, BoardCardHandle::RightConnection,
		header, BoardCardHandle::LeftConnection,
		BoardConnectionRouting::Curved);

	QVERIFY(!view.grab().isNull());
}

QTEST_MAIN(TestBoard)
#include "test_board.moc"
