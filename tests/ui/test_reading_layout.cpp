#include "Libs/Engine/themes/reading_layout_theme.h"

#include <QDir>
#include <QFile>
#include <QMargins>
#include <QTemporaryDir>
#include <QtTest/QtTest>

namespace {

/// Записать текст в файл; каталог должен существовать.
bool writeTextFile(const QString& path, const QByteArray& text) {
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return false;
	}

	return file.write(text) == text.size();
}

} // namespace

/// Отступы области чтения: тема задаёт их в assets/themes/{theme}/reading.yaml.
class TestReadingLayout : public QObject {
	Q_OBJECT

private slots:
	void fileNameIsReadingYaml();
	void defaultsWithoutTheme();
	void parsesContentMargins();
	void missingKeysUseDefaults();
	void invalidValuesAreIgnored();
	void referenceThemeSetsContentMargins();
};

void TestReadingLayout::fileNameIsReadingYaml() {
	QVERIFY(ReadingLayoutTheme::fileName().endsWith(QStringLiteral("reading.yaml")));
}

void TestReadingLayout::defaultsWithoutTheme() {
	// Темы нет — действуют умолчания, а не нулевые отступы.
	const auto missing = ReadingLayoutTheme::loadFromFile(
		QStringLiteral("no/such/reading.yaml"));
	QVERIFY(missing.isEmpty());
	QCOMPARE(missing.contentMargins(), ReadingLayoutTheme::defaultContentMargins());

	const auto emptyDirectory = ReadingLayoutTheme::loadFromThemeDirectory(QString());
	QVERIFY(emptyDirectory.isEmpty());
	QCOMPARE(emptyDirectory.contentMargins(), ReadingLayoutTheme::defaultContentMargins());

	// Поля по умолчанию: сверху и снизу 16, слева и справа 24.
	QCOMPARE(ReadingLayoutTheme::defaultContentMargins(), QMargins(24, 16, 24, 16));
}

void TestReadingLayout::parsesContentMargins() {
	// Given: тема задаёт все четыре отступа области чтения.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(ReadingLayoutTheme::fileName());
	QVERIFY(writeTextFile(path, R"(content:
  top: 10
  right: 30
  bottom: 12
  left: 34
)"));

	// When
	const auto theme = ReadingLayoutTheme::loadFromThemeDirectory(dir.path());

	// Then: отступы читаются в порядке QMargins(left, top, right, bottom).
	QVERIFY(!theme.isEmpty());
	QCOMPARE(theme.contentMargins(), QMargins(34, 10, 30, 12));
	QCOMPARE(theme.contentMargins().left(), 34);
	QCOMPARE(theme.contentMargins().top(), 10);
	QCOMPARE(theme.contentMargins().right(), 30);
	QCOMPARE(theme.contentMargins().bottom(), 12);
}

void TestReadingLayout::missingKeysUseDefaults() {
	// Given: задан только верхний отступ.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(ReadingLayoutTheme::fileName());
	QVERIFY(writeTextFile(path, R"(content:
  top: 5
)"));

	// When
	const auto theme = ReadingLayoutTheme::loadFromFile(path);

	// Then: остальные стороны берутся из умолчаний.
	QVERIFY(!theme.isEmpty());
	QCOMPARE(theme.contentMargins(), QMargins(24, 5, 24, 16));
}

void TestReadingLayout::invalidValuesAreIgnored() {
	// Given: отрицательный, нечисловой и дробный отступы.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(ReadingLayoutTheme::fileName());
	QVERIFY(writeTextFile(path, R"(content:
  top: -4
  right: "широко"
  bottom: 7.5
)"));

	// When
	const auto theme = ReadingLayoutTheme::loadFromFile(path);

	// Then: ни одно значение не принято, поэтому тема пустая, а отступы —
	// умолчания.
	QVERIFY(theme.isEmpty());
	QCOMPARE(theme.contentMargins(), ReadingLayoutTheme::defaultContentMargins());
}

void TestReadingLayout::referenceThemeSetsContentMargins() {
	// Эталонная тема поставляется с отступами области чтения.
	const QString themeDir = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR) +
		QStringLiteral("/assets/themes/dark");
	const auto theme = ReadingLayoutTheme::loadFromThemeDirectory(themeDir);

	QVERIFY(!theme.isEmpty());
	QVERIFY(theme.contentMargins().left() > 0);
	QVERIFY(theme.contentMargins().top() > 0);
	QCOMPARE(theme.contentMargins().right(), theme.contentMargins().left());
	QCOMPARE(theme.contentMargins().bottom(), theme.contentMargins().top());
}

QTEST_MAIN(TestReadingLayout)
#include "test_reading_layout.moc"
