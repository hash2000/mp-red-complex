#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_span.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"
#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_highlighter.h"
#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Content/TextEditorModule/widgets/highlighting_rules_widget.h"
#include "basewidgets/test_language_database.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/Engine/scripting/bootstrap/bootstrap_context_builder.h"
#include "Libs/Engine/scripting/bootstrap/bootstrap_manager.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/Resources/resources.h"

#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QtTest/QtTest>

#include <memory>
#include <vector>

namespace {

QString configurationsDirectory() {
	return QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR);
}

QString themeDirectory() {
	return configurationsDirectory() + QStringLiteral("/assets/themes/dark");
}

QColor spanColor(const HighlightSpan& span) {
	return span.format ? span.format->foreground().color() : QColor();
}

/// Контроллер без команд и сервисов: нужен только глобальный контекст
/// с описанием типов баз.
class TestController : public DocumentsUiController {
public:
	explicit TestController(Resources* resources) : DocumentsUiController(resources) {}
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

QString readTextFile(const QString& path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		return { };
	}

	return QString::fromUtf8(file.readAll());
}

bool writeTextFile(const QString& path, const QString& content) {
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
		return false;
	}

	file.write(content.toUtf8());
	return file.error() == QFileDevice::NoError;
}

bool copyDirectoryContents(const QString& from, const QString& to) {
	const QDir source(from);
	if (!source.exists() || !QDir().mkpath(to)) {
		return false;
	}

	for (const auto& entry : source.entryInfoList(
		QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
		const auto target = QDir(to).filePath(entry.fileName());
		if (entry.isDir()) {
			if (!copyDirectoryContents(entry.absoluteFilePath(), target)) {
				return false;
			}
		}
		else if (!QFile::copy(entry.absoluteFilePath(), target)) {
			return false;
		}
	}

	return true;
}

/// Объявляет тип базы `highlighting` с миграциями из эталонной конфигурации.
/// Контексты сохраняются в keepAlive: CommandController хранит слабые ссылки.
void addHighlightingDatabaseType(TestController& controller,
	std::vector<std::shared_ptr<CommandContext>>& keepAlive) {
	const auto root = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR);
	const auto readMigration = [&root](const QString& fileName) {
		return readTextFile(root
			+ QStringLiteral("/database_types/migrations/text_chunks/") + fileName);
	};
	const auto addMigration = [](QVariantList& migrations, qint64 version,
		const QString& description, const QString& up, const QString& down) {
		QVariantMap migration;
		migration.insert("version", QVariant::fromValue<qint64>(version));
		migration.insert("description", description);
		migration.insert("up", up);
		migration.insert("down", down);
		migrations.append(migration);
	};

	QVariantList migrations;
	addMigration(migrations, 20261201120000LL,
		QStringLiteral("Initialize highlighting database"),
		readMigration(QStringLiteral("20261201120000-up-Initialize-highlighting.sql")),
		readMigration(QStringLiteral("20261201120000-down.sql")));
	addMigration(migrations, 20261202090000LL,
		QStringLiteral("Add popular languages"),
		readMigration(QStringLiteral("20261202090000-up-Add-popular-languages.sql")),
		readMigration(QStringLiteral("20261202090000-down.sql")));
	addMigration(migrations, 20261203120000LL,
		QStringLiteral("Add JavaScript and TypeScript"),
		readMigration(QStringLiteral("20261203120000-up-Add-javascript-typescript.sql")),
		readMigration(QStringLiteral("20261203120000-down.sql")));
	addMigration(migrations, 20261208120000LL,
		QStringLiteral("Add fold modes"),
		readMigration(QStringLiteral("20261208120000-up-Add-fold-modes.sql")),
		readMigration(QStringLiteral("20261208120000-down.sql")));
	addMigration(migrations, 20261229120000LL,
		QStringLiteral("Improve Markdown list and table rules"),
		readMigration(QStringLiteral("20261229120000-up-Improve-markdown-list-table.sql")),
		readMigration(QStringLiteral("20261229120000-down.sql")));
	for (const auto& migration : migrations) {
		QVERIFY(!migration.toMap().value("up").toString().isEmpty());
	}

	auto databaseContext = controller.globalContext()->createScopedContext(
		QStringLiteral("database"));
	auto typesContext = databaseContext->createScopedContext(QStringLiteral("types"));
	auto context = typesContext->createScopedContext(QStringLiteral("text_chunks"));
	keepAlive.push_back(databaseContext);
	keepAlive.push_back(typesContext);
	keepAlive.push_back(context);

	context->setVariable(QStringLiteral("encrypted"), false);
	context->setVariable(QStringLiteral("migrations"), migrations);
	context->setVariable(QStringLiteral("wal.checkInterval"), 60000);
	context->setVariable(QStringLiteral("wal.maxSizeMb"), 10);
}

/// Собирает фрагменты строки обработчиком языка без QTextDocument.
QVector<HighlightSpan> lineSpans(const HighlightLanguage& language, const QString& line,
	int state = 0, int* nextState = nullptr) {
	QVector<HighlightSpan> spans;
	const int next = language.handler->highlightLine(line, state,
		[&spans](const HighlightSpan& span) { spans.append(span); });
	if (nextState) {
		*nextState = next;
	}
	return spans;
}

bool hasColor(const QVector<HighlightSpan>& spans, int start, int length,
	const QString& color) {
	const QColor expected(color);
	for (const auto& span : spans) {
		if (span.start == start && span.length == length && spanColor(span) == expected) {
			return true;
		}
	}

	return false;
}

bool hasColorAt(const QVector<HighlightSpan>& spans, int start, const QColor& color) {
	for (const auto& span : spans) {
		if (span.start == start && spanColor(span) == color) {
			return true;
		}
	}

	return false;
}

} // namespace

class TestHighlighters : public QObject {
	Q_OBJECT

private slots:
	void themeStylesAreLoaded();
	void themeLanguageOverridesGroup();
	void providerIsTheOnlyRuleSource();
	void languagesAreFoundByExtensionAndMime();
	void popularLanguagesHighlightBasicSyntax();
	void jsonRulesComeFromTheme();
	void blockCommentSpansLines();
	void markdownFenceDelegatesToLanguage();
	void markdownListsAndTablesHighlightOnlyMarkers();
	void htmlScriptAndCommentAreHandled();
	void htmlMultiLineTagsDoNotCaptureRestOfFile();
	void userLanguageIsSavedAndRemoved();
	void highlighterFormatsDocumentBlocks();
	void userRulesDocumentSavesLanguage();
	void editorLanguageCombosAreFilled();
	void languagesAreLoadedFromDatabase();
	void oldProfileGetsHighlightingDatabase();
	void oldHighlightingDescriptionGetsNewMigration();
};

void TestHighlighters::themeStylesAreLoaded() {
	HighlightTheme theme;
	QVERIFY(theme.load(themeDirectory()));
	QVERIFY(!theme.isEmpty());

	const auto* comment = theme.format(QStringLiteral("json"), QStringLiteral("comment"));
	QVERIFY(comment);
	QCOMPARE(comment->foreground().color(), QColor(QStringLiteral("#6A9955")));
	QVERIFY(comment->fontItalic());

	const auto* keyword = theme.format(QStringLiteral("bash"), QStringLiteral("keyword"));
	QVERIFY(keyword);
	QCOMPARE(keyword->foreground().color(), QColor(QStringLiteral("#569CD6")));
}

void TestHighlighters::themeLanguageOverridesGroup() {
	HighlightTheme theme;
	QVERIFY(theme.load(themeDirectory()));

	// Общая группа heading задана в highlighting.yaml, а размеры заголовков
	// Markdown переопределены отдельным файлом highlighting/markdown.yaml.
	const auto* heading1 = theme.format(QStringLiteral("markdown"), QStringLiteral("heading1"));
	QVERIFY(heading1);
	QCOMPARE(heading1->fontPointSize(), 24.0);

	const auto* heading = theme.format(QStringLiteral("markdown"), QStringLiteral("heading"));
	QVERIFY(heading);
	QCOMPARE(heading->foreground().color(), QColor(QStringLiteral("#569CD6")));

	// Списки и таблицы не красят текст ярким цветом: только маркер спокойный
	// бирюзовый, разделители таблиц — приглушённый серый.
	const auto* list = theme.format(QStringLiteral("markdown"), QStringLiteral("list"));
	QVERIFY(list);
	QCOMPARE(list->foreground().color(), QColor(QStringLiteral("#D4D4D4")));
	QVERIFY(!list->font().bold());

	const auto* marker = theme.format(QStringLiteral("markdown"), QStringLiteral("list_marker"));
	QVERIFY(marker);
	QCOMPARE(marker->foreground().color(), QColor(QStringLiteral("#4EC9B0")));

	const auto* table = theme.format(QStringLiteral("markdown"), QStringLiteral("table"));
	QVERIFY(table);
	QCOMPARE(table->foreground().color(), QColor(QStringLiteral("#808080")));
}

void TestHighlighters::providerIsTheOnlyRuleSource() {
	Resources resources;
	resources.Directories.set(QStringLiteral("path.theme"), QDir(themeDirectory()));

	// Без базы `highlighting` языков нет: YAML-запасного источника больше нет.
	LanguageService service(&resources);
	QVERIFY(!service.usesDefinitionProvider());
	QVERIFY(service.languages().isEmpty());
	QVERIFY(!service.language(QStringLiteral("json")));

	HighlightLanguageSpec spec;
	spec.id = QStringLiteral("my-log");
	spec.name = QStringLiteral("Мой журнал");
	spec.mimeType = QStringLiteral("text/x-my-log");
	spec.handler = QStringLiteral("simple");
	HighlightRuleSpec rule;
	rule.kind = QStringLiteral("pattern");
	rule.pattern = QStringLiteral("ERROR");
	rule.style = QStringLiteral("important");
	spec.rules.append(rule);

	QString error;
	QVERIFY(!service.saveUserLanguage(spec, &error));
	QVERIFY(!error.isEmpty());
}

void TestHighlighters::popularLanguagesHighlightBasicSyntax() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	const auto expectAt = [&service](const QString& languageId, const QString& line,
		int start, const QString& color) {
		const auto* language = service.language(languageId);
		QVERIFY2(language, qPrintable(languageId));
		const auto spans = lineSpans(*language, line);
		QVERIFY2(hasColorAt(spans, start, QColor(color)),
			qPrintable(QStringLiteral("%1: нет стиля в позиции %2 для %3")
				.arg(languageId).arg(start).arg(line)));
	};

	// XML: тег, атрибут и значение атрибута.
	expectAt(QStringLiteral("xml"), QStringLiteral("<item id=\"1\">"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("xml"), QStringLiteral("<item id=\"1\">"), 6,
		QStringLiteral("#9CDCFE"));
	expectAt(QStringLiteral("xml"), QStringLiteral("<item id=\"1\">"), 9,
		QStringLiteral("#CE9178"));

	expectAt(QStringLiteral("sql"), QStringLiteral("SELECT * FROM t;"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("yaml"), QStringLiteral("key: value"), 0,
		QStringLiteral("#CE9178"));
	expectAt(QStringLiteral("cpp"), QStringLiteral("int main() { // c"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("csharp"), QStringLiteral("public class C { }"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("cmake"), QStringLiteral("add_executable(app main.cpp)"), 0,
		QStringLiteral("#DCDCAA"));
	expectAt(QStringLiteral("makefile"), QStringLiteral("all: build"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("diff"), QStringLiteral("+added"), 0,
		QStringLiteral("#98C379"));
	expectAt(QStringLiteral("ini"), QStringLiteral("[main]"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("powershell"), QStringLiteral("$true"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("powershell"), QStringLiteral("Get-ChildItem"), 0,
		QStringLiteral("#DCDCAA"));
	// JavaScript/TypeScript: ключевые слова, строки и числа.
	expectAt(QStringLiteral("javascript"), QStringLiteral("const x = 1;"), 0,
		QStringLiteral("#569CD6"));
	expectAt(QStringLiteral("javascript"), QStringLiteral("const x = 1;"), 10,
		QStringLiteral("#B5CEA8"));
	expectAt(QStringLiteral("javascript"), QStringLiteral("const s = \"text\";"), 10,
		QStringLiteral("#CE9178"));
	// Объявление с именем подсвечивается стилем функции (правило выше).
	expectAt(QStringLiteral("typescript"), QStringLiteral("interface A {}"), 0,
		QStringLiteral("#DCDCAA"));
	expectAt(QStringLiteral("typescript"), QStringLiteral("let n: number = 1;"), 0,
		QStringLiteral("#569CD6"));
}

void TestHighlighters::languagesAreFoundByExtensionAndMime() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	QCOMPARE(static_cast<int>(service.languages().size()), 19);

	const auto* json = service.languageForExtension(QStringLiteral(".json"));
	QVERIFY(json);
	QCOMPARE(json->id(), QStringLiteral("json"));

	const auto* bash = service.languageForMimeType(QStringLiteral("text/x-sh"));
	QVERIFY(bash);
	QCOMPARE(bash->id(), QStringLiteral("bash"));

	const auto* markdown = service.languageForFile(QStringLiteral("/tmp/readme.md"));
	QVERIFY(markdown);
	QCOMPARE(markdown->id(), QStringLiteral("markdown"));

	// Популярные форматы и файлы без обычного расширения.
	const auto expectFile = [&service](const QString& path, const QString& id) {
		const auto* language = service.languageForFile(path);
		QVERIFY2(language, qPrintable(path));
		QCOMPARE(language->id(), id);
	};
	expectFile(QStringLiteral("/tmp/readme.yaml"), QStringLiteral("yaml"));
	expectFile(QStringLiteral("/tmp/query.sql"), QStringLiteral("sql"));
	expectFile(QStringLiteral("/tmp/main.cpp"), QStringLiteral("cpp"));
	expectFile(QStringLiteral("/tmp/Program.cs"), QStringLiteral("csharp"));
	expectFile(QStringLiteral("/tmp/app.xaml"), QStringLiteral("xml"));
	expectFile(QStringLiteral("/tmp/style.xsl"), QStringLiteral("xml"));
	expectFile(QStringLiteral("/tmp/CMakeLists.txt"), QStringLiteral("cmake"));
	expectFile(QStringLiteral("/tmp/Makefile"), QStringLiteral("makefile"));
	expectFile(QStringLiteral("/tmp/fix.diff"), QStringLiteral("diff"));
	expectFile(QStringLiteral("/tmp/settings.ini"), QStringLiteral("ini"));
	expectFile(QStringLiteral("/tmp/build.ps1"), QStringLiteral("powershell"));

	// Идентификатор, расширение без точки и mime-тип равнозначны.
	QCOMPARE(service.language(QStringLiteral("json")), json);
	QCOMPARE(service.language(QStringLiteral(".json")), json);
	QCOMPARE(service.language(QStringLiteral("application/json")), json);
}

void TestHighlighters::jsonRulesComeFromTheme() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	const auto* json = service.language(QStringLiteral("json"));
	QVERIFY(json);
	QVERIFY(json->rules);
	QVERIFY(!json->rules->isEmpty());

	// Ключ объекта окрашивается стилем key из темы.
	const auto spans = lineSpans(*json, QStringLiteral(R"("name": "value")"));
	QVERIFY(hasColor(spans, 0, 7, QStringLiteral("#CE9178")));

	// Комментарий — правило из базы правил, а не из темы.
	const auto comment = lineSpans(*json, QStringLiteral("// comment"));
	QVERIFY(hasColor(comment, 0, 10, QStringLiteral("#6A9955")));
}

void TestHighlighters::blockCommentSpansLines() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	const auto* json = service.language(QStringLiteral("json"));
	const auto* rules = json ? json->rules.get() : nullptr;
	QVERIFY(rules);
	QVERIFY(rules->hasBlockRules());

	const auto first = lineSpans(*json, QStringLiteral("/* начало"));
	QCOMPARE(first.size(), 1);
	QCOMPARE(spanColor(first.first()), QColor(QStringLiteral("#6A9955")));

	const int state = json->handler->highlightLine(QStringLiteral("/* начало"), 0,
		[](const HighlightSpan&) { });
	QVERIFY(state > 0);

	const auto middle = lineSpans(*json, QStringLiteral("продолжение"), state);
	QCOMPARE(middle.size(), 1);
	QCOMPARE(spanColor(middle.first()), QColor(QStringLiteral("#6A9955")));

	const int closed = json->handler->highlightLine(QStringLiteral("конец */"), state,
		[](const HighlightSpan&) { });
	QCOMPARE(closed, 0);
}

void TestHighlighters::markdownFenceDelegatesToLanguage() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	const auto* markdown = service.language(QStringLiteral("markdown"));
	QVERIFY(markdown);
	QCOMPARE(markdown->handlerId, QStringLiteral("markdown"));

	// Заголовок подсвечивается простыми правилами Markdown.
	const auto heading = lineSpans(*markdown, QStringLiteral("# Heading"));
	QVERIFY(!heading.isEmpty());
	QCOMPARE(spanColor(heading.first()), QColor(QStringLiteral("#569CD6")));

	// Ограждение открывает блок кода и получает стиль fenced_code.
	const int inside = markdown->handler->highlightLine(QStringLiteral("```bash"), 0,
		[](const HighlightSpan&) { });
	QVERIFY(inside > 0);

	// Внутри блока работает язык содержимого: комментарий Bash, а не
	// заголовок Markdown.
	const auto commentSpans = lineSpans(*markdown, QStringLiteral("# comment"), inside);
	QVERIFY(hasColor(commentSpans, 0, 9, QStringLiteral("#6A9955")));

	const int closed = markdown->handler->highlightLine(QStringLiteral("```"), inside,
		[](const HighlightSpan&) { });
	QCOMPARE(closed, 0);

	// После закрытия снова действуют правила Markdown.
	const auto again = lineSpans(*markdown, QStringLiteral("# Again"));
	QVERIFY(hasColor(again, 0, 7, QStringLiteral("#569CD6")));
}

void TestHighlighters::markdownListsAndTablesHighlightOnlyMarkers() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	const auto* markdown = service.language(QStringLiteral("markdown"));
	QVERIFY(markdown);

	const QString bullet = QStringLiteral("- Обычный текст пункта");
	const auto bulletSpans = lineSpans(*markdown, bullet);
	QVERIFY(hasColor(bulletSpans, 0, 2, QStringLiteral("#4EC9B0")));
	for (const auto& span : bulletSpans) {
		// Никакого кислотно-жёлтого оформления и сплошного цветного пункта.
		QVERIFY(spanColor(span) != QColor(QStringLiteral("#FFE66D")));
		QVERIFY(span.start + span.length < bullet.size());
	}

	const QString numbered = QStringLiteral("12. Второй пункт");
	const auto numberedSpans = lineSpans(*markdown, numbered);
	QVERIFY(hasColor(numberedSpans, 0, 4, QStringLiteral("#4EC9B0")));

	const QString row = QStringLiteral("| Ячейка | **Жирный** |");
	const auto rowSpans = lineSpans(*markdown, row);
	QVERIFY(hasColor(rowSpans, 0, 1, QStringLiteral("#808080")));
	QVERIFY(hasColorAt(rowSpans, row.indexOf(QLatin1Char('|'), 1), QColor(QStringLiteral("#808080"))));
	for (const auto& span : rowSpans) {
		// Сам текст ячейки (индекс 2..8) не перекрывается стилем table.
		QVERIFY(spanColor(span) != QColor(QStringLiteral("#569CD6")));
		QVERIFY(!(span.start <= 2 && span.start + span.length > 2));
	}
	// Внутри ячейки снова работает встроенное форматирование (**...**).
	bool boldFound = false;
	for (const auto& span : rowSpans) {
		if (span.format && span.format->font().bold()) {
			boldFound = true;
		}
	}
	QVERIFY(boldFound);

	const auto separator = lineSpans(*markdown, QStringLiteral("|---|---|"));
	QVERIFY(!separator.isEmpty());
	QVERIFY(hasColorAt(separator, 0, QColor(QStringLiteral("#808080"))));
}

void TestHighlighters::htmlMultiLineTagsDoNotCaptureRestOfFile() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	const auto* html = service.language(QStringLiteral("html"));
	QVERIFY(html);

	// Настоящие страницы разбивают теги по строкам: <meta ... /> занимает
	// несколько строк. После закрытия такого тега разбор обязан вернуться
	// к обычному HTML, а не считать остаток файла вложенным языком.
	const QStringList lines = {
		QStringLiteral("<html lang=\"ru\">"),
		QStringLiteral("  <meta"),
		QStringLiteral("    charset=\"utf-8\""),
		QStringLiteral("  />"),
		QStringLiteral("  <p>Текст</p>"),
		QStringLiteral("  <style>"),
		QStringLiteral("    .x { color: red; }"),
		QStringLiteral("  </style>"),
		QStringLiteral("  <p>После стиля</p>"),
	};

	PagedTextHighlighter highlighter;
	highlighter.setLanguageService(&service);
	highlighter.setLanguage(html);
	highlighter.setLineSource([&lines](int line) {
		return line >= 0 && line < lines.size() ? lines.at(line) : QString();
	});
	highlighter.setLineCount(lines.size());

	const QColor tagColor(QStringLiteral("#569CD6"));
	const auto hasSpan = [](const QVector<PagedTextSpan>& spans, int start, int length,
		const QColor& color) {
		for (const auto& span : spans) {
			if (span.start == start && span.length == length
				&& span.format.foreground().color() == color) {
				return true;
			}
		}
		return false;
	};

	QVERIFY(hasSpan(highlighter.spansForLine(0, lines.at(0)), 0, 5, tagColor));
	QVERIFY(!highlighter.spansForLine(1, lines.at(1)).isEmpty());
	QVERIFY(!highlighter.spansForLine(2, lines.at(2)).isEmpty());
	QVERIFY(hasSpan(highlighter.spansForLine(3, lines.at(3)), 2, 2, tagColor));

	// Если многострочный тег «проглотил» состояние, здесь не будет тегов.
	const auto paragraph = highlighter.spansForLine(4, lines.at(4));
	QVERIFY2(hasSpan(paragraph, 2, 2, tagColor),
		"после многострочного тега перестал подсвечиваться обычный HTML");
	QVERIFY(hasSpan(paragraph, 4, 1, tagColor));

	// Блок style закрывается, и разбор снова возвращается к HTML.
	const auto afterStyle = highlighter.spansForLine(8, lines.at(8));
	QVERIFY2(hasSpan(afterStyle, 2, 2, tagColor),
		"после </style> перестал подсвечиваться обычный HTML");
}

void TestHighlighters::htmlScriptAndCommentAreHandled() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	const auto* html = service.language(QStringLiteral("html"));
	QVERIFY(html);

	// Тег и его закрывающая скобка.
	const auto tagSpans = lineSpans(*html, QStringLiteral("<div class=\"x\">"));
	QVERIFY(hasColor(tagSpans, 0, 4, QStringLiteral("#569CD6")));
	QVERIFY(hasColor(tagSpans, 14, 1, QStringLiteral("#569CD6")));

	// Многострочный открывающий тег: имя тега на первой строке, `>` — на
	// третьей; состояние ведёт обработчик.
	const auto first = lineSpans(*html, QStringLiteral("  <script"));
	QVERIFY(hasColor(first, 2, 7, QStringLiteral("#569CD6")));

	const int opening = html->handler->highlightLine(QStringLiteral("  <script"), 0,
		[](const HighlightSpan&) { });
	QVERIFY(opening > 0);

	const int opened = html->handler->highlightLine(QStringLiteral("    src=\"x\""), opening,
		[](const HighlightSpan&) { });
	QVERIFY(opened > 0);

	const auto closing = lineSpans(*html, QStringLiteral("  ></script>"), opened);
	QVERIFY(hasColor(closing, 2, 1, QStringLiteral("#569CD6")));
	QVERIFY(hasColor(closing, 3, 8, QStringLiteral("#569CD6")));
	QVERIFY(hasColor(closing, 11, 1, QStringLiteral("#569CD6")));

	// Многострочный комментарий.
	const int comment = html->handler->highlightLine(QStringLiteral("<!-- начало"), 0,
		[](const HighlightSpan&) { });
	QVERIFY(comment > 0);

	const auto commentLine = lineSpans(*html, QStringLiteral("текст -->"), comment);
	QCOMPARE(commentLine.size(), 1);
	QCOMPARE(spanColor(commentLine.first()), QColor(QStringLiteral("#6A9955")));

	// Содержимое <script type="application/json"> подсвечивается JSON.
	const int jsonInside = html->handler->highlightLine(
		QStringLiteral("<script type=\"application/json\">"), 0,
		[](const HighlightSpan&) { });
	QVERIFY(jsonInside > 0);

	const auto jsonLine = lineSpans(*html, QStringLiteral(R"("key": 1)"), jsonInside);
	QVERIFY(hasColor(jsonLine, 0, 6, QStringLiteral("#CE9178")));
}

void TestHighlighters::userLanguageIsSavedAndRemoved() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();
	QCOMPARE(static_cast<int>(service.languages().size()), 19);

	HighlightLanguageSpec spec;
	spec.id = QStringLiteral("my-log");
	spec.name = QStringLiteral("Мой журнал");
	spec.mimeType = QStringLiteral("text/x-my-log");
	spec.extensions = QStringList{ QStringLiteral("log") };
	spec.handler = QStringLiteral("simple");

	HighlightRuleSpec rule;
	rule.kind = QStringLiteral("pattern");
	rule.pattern = QStringLiteral("ERROR");
	rule.style = QStringLiteral("important");
	rule.priority = 1;
	spec.rules.append(rule);

	QString error;
	QVERIFY2(service.saveUserLanguage(spec, &error), qPrintable(error));
	QVERIFY(service.isUserLanguage(QStringLiteral("my-log")));
	QCOMPARE(static_cast<int>(service.languages().size()), 20);

	const auto* savedLanguage = service.language(QStringLiteral("my-log"));
	QVERIFY(savedLanguage);

	const auto* language = service.language(QStringLiteral("my-log"));
	QVERIFY(language);
	QCOMPARE(language->info.name, QStringLiteral("Мой журнал"));
	QVERIFY(language->info.extensions.contains(QStringLiteral(".log")));

	const auto spans = lineSpans(*language, QStringLiteral("ERROR: сбой"));
	QVERIFY(hasColor(spans, 0, 5, QStringLiteral("#FF6B6B")));

	// Повторное сохранение обновляет язык на месте: указатели, выданные
	// редакторам, остаются действительными.
	HighlightLanguageSpec updated = spec;
	updated.name = QStringLiteral("Журнал");
	QVERIFY2(service.saveUserLanguage(updated, &error), qPrintable(error));
	QCOMPARE(service.language(QStringLiteral("my-log")), savedLanguage);
	QCOMPARE(savedLanguage->info.name, QStringLiteral("Журнал"));

	QVERIFY(service.removeUserLanguage(QStringLiteral("my-log"), &error));
	QVERIFY(!service.language(QStringLiteral("my-log")));
	QCOMPARE(static_cast<int>(service.languages().size()), 19);

	// Неверное правило не сохраняется и не попадает в конфигурацию.
	HighlightLanguageSpec broken = spec;
	broken.rules.first().pattern = QStringLiteral("([");
	QVERIFY(!service.saveUserLanguage(broken, &error));
	QVERIFY(!error.isEmpty());
}

void TestHighlighters::highlighterFormatsDocumentBlocks() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();

	QTextDocument document;
	Highlighter highlighter(&service, &document);
	QVERIFY(highlighter.setLanguage(QStringLiteral("json")));

	document.setPlainText(QStringLiteral("/* комментарий\nстрока\n*/\n\"key\": 1"));
	highlighter.rehighlight();

	const auto formats = [&document](int block) {
		return document.findBlockByNumber(block).layout()->formats();
	};

	const QColor commentColor(QStringLiteral("#6A9955"));
	const auto isComment = [&commentColor](const QVector<QTextLayout::FormatRange>& ranges) {
		for (const auto& range : ranges) {
			if (range.format.foreground().color() == commentColor) {
				return true;
			}
		}
		return false;
	};

	// Состояние блочного правила переходит между строками: комментарий
	// остаётся комментарием до закрывающего маркера.
	QVERIFY(isComment(formats(0)));
	QVERIFY(isComment(formats(1)));
	QVERIFY(isComment(formats(2)));

	// После закрытия комментария снова действуют обычные правила JSON.
	const auto key = formats(3);
	QVERIFY(!isComment(key));
	bool keyColored = false;
	for (const auto& range : key) {
		if (range.format.foreground().color() == QColor(QStringLiteral("#CE9178"))) {
			keyColored = true;
		}
	}
	QVERIFY(keyColored);
}

void TestHighlighters::userRulesDocumentSavesLanguage() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();
	HighlightingRulesWidget widget(&service);

	auto* idEdit = widget.findChild<QLineEdit*>(QStringLiteral("HighlightingRulesIdEdit"));
	auto* nameEdit = widget.findChild<QLineEdit*>(QStringLiteral("HighlightingRulesNameEdit"));
	auto* mimeEdit = widget.findChild<QLineEdit*>(QStringLiteral("HighlightingRulesMimeEdit"));
	auto* extensionsEdit = widget.findChild<QLineEdit*>(
		QStringLiteral("HighlightingRulesExtensionsEdit"));
	auto* addRule = widget.findChild<QPushButton*>(
		QStringLiteral("HighlightingRulesAddRuleButton"));
	auto* saveButton = widget.findChild<QPushButton*>(
		QStringLiteral("HighlightingRulesSaveButton"));
	auto* table = widget.findChild<QTableWidget*>(
		QStringLiteral("HighlightingRulesRulesTable"));
	QVERIFY(idEdit && nameEdit && mimeEdit && extensionsEdit && addRule && saveButton && table);

	idEdit->setText(QStringLiteral("my-log"));
	nameEdit->setText(QStringLiteral("Мой журнал"));
	mimeEdit->setText(QStringLiteral("text/x-my-log"));
	extensionsEdit->setText(QStringLiteral(".log"));

	addRule->click();
	QCOMPARE(table->rowCount(), 1);
	table->item(0, 1)->setText(QStringLiteral("ERROR"));
	table->item(0, 4)->setText(QStringLiteral("1"));
	auto* style = qobject_cast<QComboBox*>(table->cellWidget(0, 3));
	QVERIFY(style);
	style->setCurrentText(QStringLiteral("important"));
	QVERIFY(widget.isModified());

	saveButton->click();
	QVERIFY2(!widget.isModified(), "после сохранения правок быть не должно");

	const auto* language = service.language(QStringLiteral("my-log"));
	QVERIFY(language);
	QCOMPARE(language->info.mimeType, QStringLiteral("text/x-my-log"));
	QVERIFY(language->info.extensions.contains(QStringLiteral(".log")));

	const auto spans = lineSpans(*language, QStringLiteral("ERROR: сбой"));
	QVERIFY(hasColor(spans, 0, 5, QStringLiteral("#FF6B6B")));
}

void TestHighlighters::editorLanguageCombosAreFilled() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));
	LanguageService& service = *database.service();
	FormatterPluginManager formatters(database.resourcesPtr());

	// Виртуальный редактор больших файлов: язык выбирается в свойствах.
	PagedTextDocument paged(&service, &formatters);
	auto* pagedProperties = paged.createPropertiesEditor(nullptr);
	auto* pagedCombo = pagedProperties->findChild<QComboBox*>(
		QStringLiteral("PagedHighlightingCombo"));
	QVERIFY(pagedCombo);
	QVERIFY2(pagedCombo->count() >= 7, "в списке языков нет загруженных языков");
}

void TestHighlighters::languagesAreLoadedFromDatabase() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	Resources resources;
	resources.Directories.set(QStringLiteral("path.profile"), QDir(directory.path()));
	resources.Directories.set(QStringLiteral("path.databases"),
		QDir(directory.path()).filePath(QStringLiteral("data")));
	resources.Directories.set(QStringLiteral("path.theme"), QDir(themeDirectory()));
	resources.Directories.set(QStringLiteral("path.configurations"),
		QDir(configurationsDirectory()));

	TestController controller(&resources);
	std::vector<std::shared_ptr<CommandContext>> contexts;
	addHighlightingDatabaseType(controller, contexts);

	DatabasesService databases(&resources, controller.globalContext());
	LanguageService service(&resources);
	service.setDefinitionProvider(std::make_unique<LanguageDbProvider>(&databases));

	QVERIFY(service.usesDefinitionProvider());
	QCOMPARE(static_cast<int>(service.languages().size()), 19);

	// Режимы сворачивания приходят из базы.
	QCOMPARE(service.language(QStringLiteral("json"))->info.foldMode,
		QStringLiteral("brackets"));
	QCOMPARE(service.language(QStringLiteral("yaml"))->info.foldMode,
		QStringLiteral("indent"));
	QCOMPARE(service.language(QStringLiteral("xml"))->info.foldMode,
		QStringLiteral("xml"));

	// Расширения из базы участвуют в автоопределении языка по файлу.
	const auto* byFile = service.languageForFile(QStringLiteral("/tmp/readme.md"));
	QVERIFY(byFile);
	QCOMPARE(byFile->id(), QStringLiteral("markdown"));

	const auto* cmake = service.languageForFile(QStringLiteral("/tmp/CMakeLists.txt"));
	QVERIFY(cmake);
	QCOMPARE(cmake->id(), QStringLiteral("cmake"));
	const auto* makefile = service.languageForFile(QStringLiteral("/tmp/Makefile"));
	QVERIFY(makefile);
	QCOMPARE(makefile->id(), QStringLiteral("makefile"));

	// Правило с end_pattern читается как start/end, без него — как pattern.
	const auto css = service.languageSpec(QStringLiteral("css"));
	QVERIFY(css);
	bool hasBlockComment = false;
	for (const auto& rule : css->rules) {
		if (rule.kind == QLatin1String("block")) {
			hasBlockComment = true;
			QVERIFY(rule.fold);
			QCOMPARE(rule.start, QStringLiteral("/\\*"));
			QCOMPARE(rule.end, QStringLiteral("\\*/"));
		}
	}
	QVERIFY(hasBlockComment);

	// Правила из базы сразу используются подсветкой.
	const auto* json = service.language(QStringLiteral("json"));
	QVERIFY(json);
	const auto spans = lineSpans(*json, QStringLiteral("\"key\": 1"));
	QVERIFY(hasColor(spans, 0, 6, QStringLiteral("#CE9178")));

	// Новые языки и их правила действительно пришли из второй миграции.
	const auto* sql = service.language(QStringLiteral("sql"));
	QVERIFY(sql);
	QVERIFY(hasColor(lineSpans(*sql, QStringLiteral("SELECT * FROM t;")), 0, 6,
		QStringLiteral("#569CD6")));
	const auto* diff = service.language(QStringLiteral("diff"));
	QVERIFY(diff);
	QVERIFY(hasColor(lineSpans(*diff, QStringLiteral("+added")), 0, 6,
		QStringLiteral("#98C379")));

	// Сохранение языка идёт в базу, а не в YAML.
	auto updated = *css;
	updated.name = QStringLiteral("CSS DB");
	QString error;
	QVERIFY2(service.saveUserLanguage(updated, &error), qPrintable(error));
	QCOMPARE(service.language(QStringLiteral("css"))->info.name, QStringLiteral("CSS DB"));

	auto* database = databases.connection(QStringLiteral("text_chunks"));
	QVERIFY(database);
	auto reader = database->prepare(
		QStringLiteral("SELECT name FROM languages WHERE id = 'css'"));
	QVERIFY(reader);
	QVERIFY(reader->next());
	QCOMPARE(reader->value(0).toString(), QStringLiteral("CSS DB"));

	// Удаление убирает и правила языка (каскад по внешнему ключу или явно).
	QVERIFY2(service.removeUserLanguage(QStringLiteral("css"), &error), qPrintable(error));
	QVERIFY(!service.language(QStringLiteral("css")));
	QCOMPARE(static_cast<int>(service.languages().size()), 18);

	auto rulesLeft = database->prepare(
		QStringLiteral("SELECT COUNT(*) FROM rules WHERE language_id = 'css'"));
	QVERIFY(rulesLeft);
	QVERIFY(rulesLeft->next());
	QCOMPARE(rulesLeft->value(0).toInt(), 0);
}

void TestHighlighters::oldProfileGetsHighlightingDatabase() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	const QDir profile(directory.path());
	const QDir configurations(configurationsDirectory());

	// Профиль предыдущей версии: старый bootstrap без типа text_chunks,
	// старые database_types и тема.
	QVERIFY(QDir().mkpath(profile.filePath(QStringLiteral("assets/themes"))));
	QVERIFY(copyDirectoryContents(configurations.filePath(QStringLiteral("assets/themes/dark")),
		profile.filePath(QStringLiteral("assets/themes/dark"))));
	QVERIFY(QDir().mkpath(profile.filePath(QStringLiteral("database_types"))));

	const QDir referenceTypes(configurations.filePath(QStringLiteral("database_types")));
	for (const auto& entry : referenceTypes.entryInfoList(
		QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
		if (entry.fileName() == QLatin1String("text_chunks")
			|| entry.fileName() == QLatin1String("text_chunks.yaml")) {
			continue;
		}

		const auto target = profile.filePath(QStringLiteral("database_types/")
			+ entry.fileName());
		if (entry.isDir()) {
			QVERIFY(copyDirectoryContents(entry.absoluteFilePath(), target));
		}
		else {
			QVERIFY(QFile::copy(entry.absoluteFilePath(), target));
		}
	}

	const auto oldBootstrap = QStringLiteral(
		"version: \"0.0.1\"\n"
		"name: old profile\n"
		"appearance:\n"
		"  theme: dark\n"
		"  application:\n"
		"    name: base\n"
		"    viewport:\n"
		"      xtype: BaseViewport\n"
		"database-types:\n"
		"  items:\n"
		"    - fetch_api\n"
		"    - messages\n"
		"    - system_router\n"
		"    - accounts\n"
		"    - game\n");
	QVERIFY(writeTextFile(profile.filePath(QStringLiteral("bootstrap.yaml")), oldBootstrap));

	Resources resources;
	resources.Directories.set(QStringLiteral("path.profile"), profile.path());
	resources.Directories.set(QStringLiteral("path.profiles"),
		profile.filePath(QStringLiteral("profiles")));
	resources.Directories.set(QStringLiteral("path.databases"),
		profile.filePath(QStringLiteral("data")));
	resources.Directories.set(QStringLiteral("path.configurations"),
		configurations.absolutePath());
	QVERIFY(resources.selectProfile(QStringLiteral("default")));

	BootstrapManager bootstrap(&resources);
	QVERIFY(bootstrap.reload());

	bool hasTextChunksType = false;
	for (const auto& type : bootstrap.config().databaseTypes) {
		if (type.name == QLatin1String("text_chunks")) {
			hasTextChunksType = true;
		}
	}
	QVERIFY2(hasTextChunksType,
		"старый профиль не получил тип базы text_chunks из эталона");

	TestController controller(&resources);
	BootstrapContextBuilder builder(&controller);
	builder.reload(bootstrap.config());

	DatabasesService databases(&resources, controller.globalContext());
	LanguageService service(&resources);
	service.setDefinitionProvider(std::make_unique<LanguageDbProvider>(&databases));
	QVERIFY(service.usesDefinitionProvider());
	QCOMPARE(static_cast<int>(service.languages().size()), 19);
}

void TestHighlighters::oldHighlightingDescriptionGetsNewMigration() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	const QDir profile(directory.path());
	const QDir configurations(configurationsDirectory());

	QVERIFY(QDir().mkpath(profile.filePath(QStringLiteral("assets/themes"))));
	QVERIFY(copyDirectoryContents(configurations.filePath(QStringLiteral("assets/themes/dark")),
		profile.filePath(QStringLiteral("assets/themes/dark"))));
	QVERIFY(copyDirectoryContents(configurations.filePath(QStringLiteral("database_types")),
		profile.filePath(QStringLiteral("database_types"))));
	QVERIFY(QFile::copy(configurations.filePath(QStringLiteral("bootstrap.yaml")),
		profile.filePath(QStringLiteral("bootstrap.yaml"))));

	// Описание типа осталось от предыдущей версии: в нём только первая
	// миграция. Вторая должна прийти из эталонной конфигурации.
	const auto oldDescription = QStringLiteral(
		"name: text_chunks\n"
		"description: Правила поиска частей текста\n"
		"migrations:\n"
		"  - version: 20261201120000\n"
		"    description: Initialize text chunks database\n"
		"    up: database_types/migrations/text_chunks/"
		"20261201120000-up-Initialize-highlighting.sql\n"
		"    down: database_types/migrations/text_chunks/"
		"20261201120000-down.sql\n");
	QVERIFY(writeTextFile(profile.filePath(QStringLiteral("database_types/text_chunks.yaml")),
		oldDescription));

	Resources resources;
	resources.Directories.set(QStringLiteral("path.profile"), profile.path());
	resources.Directories.set(QStringLiteral("path.profiles"),
		profile.filePath(QStringLiteral("profiles")));
	resources.Directories.set(QStringLiteral("path.databases"),
		profile.filePath(QStringLiteral("data")));
	resources.Directories.set(QStringLiteral("path.configurations"),
		configurations.absolutePath());
	QVERIFY(resources.selectProfile(QStringLiteral("default")));

	BootstrapManager bootstrap(&resources);
	QVERIFY(bootstrap.reload());

	const BootstrapConfig::DatabaseType* textChunks = nullptr;
	for (const auto& type : bootstrap.config().databaseTypes) {
		if (type.name == QLatin1String("text_chunks")) {
			textChunks = &type;
		}
	}
	QVERIFY(textChunks);
	QCOMPARE(textChunks->migrations.size(), size_t(5));
	QCOMPARE(textChunks->migrations.back().version, qint64(20261229120000));

	// Старое описание в профиле не мешает применить вторую миграцию:
	// после открытия базы в ней есть и популярные форматы.
	TestController controller(&resources);
	BootstrapContextBuilder builder(&controller);
	builder.reload(bootstrap.config());

	DatabasesService databases(&resources, controller.globalContext());
	LanguageService service(&resources);
	service.setDefinitionProvider(std::make_unique<LanguageDbProvider>(&databases));
	QVERIFY(service.usesDefinitionProvider());
	QCOMPARE(static_cast<int>(service.languages().size()), 19);
	QVERIFY(service.language(QStringLiteral("yaml")));
}

QTEST_MAIN(TestHighlighters)
#include "test_highlighters.moc"
