#include "Libs/BaseWidgets/properties/elided_path_field.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLabel>
#include <QSignalSpy>
#include <QToolButton>
#include <QtTest/QtTest>

namespace {

/// Путь длиннее узкого поля свойств: на экране он должен сокращаться.
const QString kLongPath = QStringLiteral(
	"C:/proj/mp-red-complex/src/Content/TextEditorModule/documents/paged_text_document.cpp");

} // namespace

class TestElidedPathField : public QObject {
	Q_OBJECT

private slots:
	void initTestCase();
	void cleanupTestCase();

	void storesFullText();
	void showsElidedTextOnNarrowWidth();
	void showsFullTextOnWideWidth();
	void copiesFullText();
	void emptyTextDisablesCopy();
	void hintIsShownInToolTip();
	void copyButtonCanBeHidden();
	void minimumWidthDoesNotDependOnText();

private:
	/// Невидимое окно-владелец: без видимого top-level окна буфер обмена
	/// Windows иногда отказывает в OpenClipboard.
	QWidget* clipboardOwner = nullptr;
};

void TestElidedPathField::initTestCase() {
	clipboardOwner = new QWidget();
	clipboardOwner->setWindowTitle(QStringLiteral("TestElidedPathField"));
	clipboardOwner->resize(200, 100);
	clipboardOwner->show();
	QTest::qWait(50);
}

void TestElidedPathField::cleanupTestCase() {
	delete clipboardOwner;
	clipboardOwner = nullptr;
}

void TestElidedPathField::storesFullText() {
	ElidedPathField field;
	field.setText(kLongPath);

	// text() всегда отдаёт полный путь, даже если на экране эллипсис.
	QCOMPARE(field.text(), kLongPath);
}

void TestElidedPathField::showsElidedTextOnNarrowWidth() {
	ElidedPathField field;
	field.setText(kLongPath);
	field.resize(240, 40);
	field.show();
	QTest::qWait(50);

	auto* label = field.label();
	QVERIFY(label);
	QVERIFY(label->text() != kLongPath);
	QVERIFY(label->text().contains(QChar(0x2026)));
	QCOMPARE(field.text(), kLongPath);
}

void TestElidedPathField::showsFullTextOnWideWidth() {
	ElidedPathField field;
	field.setText(kLongPath);
	field.resize(4000, 40);
	field.show();
	QTest::qWait(50);

	auto* label = field.label();
	QVERIFY(label);
	QCOMPARE(label->text(), kLongPath);
}

void TestElidedPathField::copiesFullText() {
	ElidedPathField field;
	field.setText(kLongPath);

	QSignalSpy spy(&field, &ElidedPathField::textCopied);
	auto* copy = field.copyButton();
	QVERIFY(copy);
	QVERIFY(copy->isEnabled());

	copy->click();

	QCOMPARE(QGuiApplication::clipboard()->text(), kLongPath);
	QCOMPARE(spy.count(), 1);
}

void TestElidedPathField::emptyTextDisablesCopy() {
	ElidedPathField field;
	QVERIFY(!field.copyButton()->isEnabled());
	QCOMPARE(field.label()->text(), field.placeholderText());

	field.setText(kLongPath);
	QVERIFY(field.copyButton()->isEnabled());

	field.setText(QString());
	QVERIFY(!field.copyButton()->isEnabled());
	QCOMPARE(field.label()->text(), QStringLiteral("—"));
}

void TestElidedPathField::hintIsShownInToolTip() {
	ElidedPathField field;
	field.setHint(QStringLiteral("Путь к файлу"));
	field.setText(kLongPath);

	const auto toolTip = field.label()->toolTip();
	QVERIFY(toolTip.contains(QStringLiteral("Путь к файлу")));
	QVERIFY(toolTip.contains(kLongPath));
}

void TestElidedPathField::copyButtonCanBeHidden() {
	ElidedPathField field;
	QVERIFY(!field.copyButton()->isHidden());

	field.setCopyButtonVisible(false);
	QVERIFY(field.copyButton()->isHidden());

	field.setCopyButtonVisible(true);
	QVERIFY(!field.copyButton()->isHidden());
}

void TestElidedPathField::minimumWidthDoesNotDependOnText() {
	ElidedPathField field;
	const int emptyWidth = field.minimumSizeHint().width();

	field.setText(kLongPath);

	// Длинный путь не увеличивает минимальную ширину: поле не растягивает
	// панель свойств по горизонтали.
	QCOMPARE(field.minimumSizeHint().width(), emptyWidth);
	QVERIFY(field.minimumSizeHint().width() < 100);
	QVERIFY(field.sizePolicy().horizontalPolicy() == QSizePolicy::Ignored);
}

QTEST_MAIN(TestElidedPathField)
#include "test_elided_path_field.moc"
