#include "Libs/BaseWidgets/formatted_list/formatted_blocks.h"
#include "Libs/BaseWidgets/formatted_list/formatted_list_view.h"

#include <QApplication>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTest>

/// Список форматированных элементов: раскладка и полоса прокрутки.
///
/// Проверяется наблюдаемое поведение: высота содержимого соответствует
/// реальным высотам элементов, а после пересчёта раскладки список остаётся
/// там, где был — в конце, если стоял в конце.
class TestFormattedListView : public QObject {
	Q_OBJECT

private slots:
	void init();
	void cleanup();

	/// Высоты элементов разной ширины: узкая область даёт более высокий
	/// перенос, и содержимое должно пересчитываться при смене ширины.
	void contentHeightFollowsViewportWidth();
	/// Заголовок h1 выше обычной строки: шапка и тело элемента считаются по
	/// своим ширинам, иначе карточка обрезается.
	void headingItemIsTallerThanPlainText();
	/// Список, стоявший в конце, остаётся в конце после достройки высот.
	void staysAtEndAfterBlocksGrow();
	/// Добавление элементов пачкой не утаскивает прокрутку у читателя.
	void appendingKeepsReaderPosition();
	/// Начало истории достигается сигналом, а не только полосой.
	void reachedStartFiresAtTop();

private:
	/// Элемент с одним текстовым блоком.
	static FormattedListItem textItem(const QString& id, const QString& text,
		int headingLevel = 0);
	FormattedListView* list = nullptr;
};

FormattedListItem TestFormattedListView::textItem(const QString& id,
	const QString& text, int headingLevel) {
	FormattedBlocks::TextBlock block;
	block.headingLevel = headingLevel;
	FormattedBlocks::Paragraph paragraph;
	paragraph.runs.append({ text, FormattedBlocks::TextNormal, {} });
	block.paragraphs.append(paragraph);

	FormattedListItem item;
	item.id = id;
	item.blocks.append({ block });
	item.style.padding = 6;
	item.style.border = QColor(Qt::gray);
	item.style.borderWidth = 1;
	return item;
}

void TestFormattedListView::init() {
	list = new FormattedListView();
	list->resize(400, 300);
}

void TestFormattedListView::cleanup() {
	delete list;
	list = nullptr;
}

void TestFormattedListView::contentHeightFollowsViewportWidth() {
	for (int index = 0; index < 20; index++) {
		list->appendItem(textItem(QStringLiteral("t%1").arg(index),
			QStringLiteral("Длинная строка текста, которая обязательно переносится "
				"по ширине области списка и занимает несколько строк подряд.")));
	}

	list->show();
	QVERIFY(QTest::qWaitForWindowExposed(list));

	const int narrowHeight = list->contentHeight();
	list->resize(900, 300);
	QApplication::processEvents();
	QApplication::processEvents();

	// Широкая область переносит текст реже: содержимое становится ниже.
	QVERIFY2(list->contentHeight() < narrowHeight,
		qPrintable(QStringLiteral("narrow=%1 wide=%2")
			.arg(narrowHeight).arg(list->contentHeight())));
}

void TestFormattedListView::headingItemIsTallerThanPlainText() {
	// Содержимое должно превышать область: иначе высота списка равна высоте
	// области и разницы между заголовком и строкой не видно.
	QVector<FormattedListItem> items;
	for (int index = 0; index < 30; index++) {
		items.append(textItem(QStringLiteral("t%1").arg(index),
			QStringLiteral("Строка %1").arg(index)));
	}
	items.append(textItem(QStringLiteral("last"),
		QStringLiteral("Обычная строка")));
	list->setItems(items);
	list->show();
	QVERIFY(QTest::qWaitForWindowExposed(list));
	QApplication::processEvents();
	QApplication::processEvents();
	const int plainHeight = list->contentHeight();

	items.last() = textItem(QStringLiteral("last"),
		QStringLiteral("Заголовок"), 1);
	list->setItems(items);
	QApplication::processEvents();
	QApplication::processEvents();

	// Шапка одинаковая, разница — высота шрифта заголовка. Раньше блок
	// заголовка считался по высоте обычной строки, и карточка обрезалась.
	QVERIFY2(list->contentHeight() > plainHeight,
		qPrintable(QStringLiteral("plain=%1 heading=%2")
			.arg(plainHeight).arg(list->contentHeight())));
}

void TestFormattedListView::staysAtEndAfterBlocksGrow() {
	list->setContentAlignment(Qt::AlignBottom);
	for (int index = 0; index < 30; index++) {
		list->appendItem(textItem(QStringLiteral("t%1").arg(index),
			QStringLiteral("Строка %1").arg(index)));
	}
	list->show();
	QVERIFY(QTest::qWaitForWindowExposed(list));
	list->scrollToEnd();

	auto* vertical = list->verticalScrollBar();
	QVERIFY(vertical->maximum() > 0);
	QCOMPARE(vertical->value(), vertical->maximum());

	// Сужаем область: строки переносятся чаще, содержимое выше, и список
	// обязан остаться в конце — у самого нового сообщения.
	list->resize(220, 300);
	QApplication::processEvents();
	QApplication::processEvents();

	QCOMPARE(vertical->value(), vertical->maximum());
}

void TestFormattedListView::appendingKeepsReaderPosition() {
	for (int index = 0; index < 40; index++) {
		list->appendItem(textItem(QStringLiteral("t%1").arg(index),
			QStringLiteral("Строка %1").arg(index)));
	}
	list->show();
	QVERIFY(QTest::qWaitForWindowExposed(list));

	auto* vertical = list->verticalScrollBar();
	list->scrollToStart();
	const int readerPosition = vertical->value();

	list->appendItems({ textItem(QStringLiteral("n1"), QStringLiteral("Новая")),
		textItem(QStringLiteral("n2"), QStringLiteral("Ещё одна")) });
	QApplication::processEvents();

	QCOMPARE(vertical->value(), readerPosition);
}

void TestFormattedListView::reachedStartFiresAtTop() {
	for (int index = 0; index < 40; index++) {
		list->appendItem(textItem(QStringLiteral("t%1").arg(index),
			QStringLiteral("Строка %1").arg(index)));
	}
	list->show();
	QVERIFY(QTest::qWaitForWindowExposed(list));

	QSignalSpy startSpy(list, &FormattedListView::reachedStart);
	list->scrollToEnd();
	startSpy.clear();
	list->scrollToStart();

	QCOMPARE(startSpy.count(), 1);
}

QTEST_MAIN(TestFormattedListView)
#include "test_formatted_list_view.moc"
