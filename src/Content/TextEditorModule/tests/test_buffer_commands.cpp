#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/Resources/resources.h"

#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"

#include "Content/TextEditorModule/commands/buffer_command.h"
#include "Content/TextEditorModule/commands/buffer_cursor_command.h"
#include "Content/TextEditorModule/commands/buffer_edit_command.h"
#include "Content/TextEditorModule/commands/buffer_read_command.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest/QtTest>

#include <memory>

namespace {

/// Контроллер с зарегистрированными командами буферов TextEditorModule.
class BufferCommandsTestController : public CommandController {
public:
	BufferCommandsTestController() : CommandController(nullptr, nullptr) {
		processor = std::make_unique<CommandProcessor>(nullptr);
		processor->registerCommand(std::make_unique<BufferCommand>());
		processor->registerCommand(std::make_unique<BufferCursorCommand>());
		processor->registerCommand(std::make_unique<BufferEditCommand>());
		processor->registerCommand(std::make_unique<BufferReadCommand>());
	}

	~BufferCommandsTestController() override = default;

	CommandProcessor* commandProcessor() const override {
		return processor.get();
	}
	ServicesRegistry* services() const override {
		return nullptr;
	}

	/// Выполнить команду с параметрами в указанном контексте.
	bool runCommand(const QString& name, const QMap<QString, QString>& parameters,
		const std::shared_ptr<CommandContext>& context) {
		return processor->executeCommand(name, parameters, context);
	}

private:
	void initContext() override {
	}

	std::unique_ptr<CommandProcessor> processor;
};

QMap<QString, QString> args(
	std::initializer_list<QPair<QString, QString>> parameters) {
	QMap<QString, QString> result;
	for (const auto& parameter : parameters) {
		result.insert(parameter.first, parameter.second);
	}
	return result;
}

bool writeTestFile(const QString& path, const QByteArray& data) {
	QFile file(path);
	return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

} // namespace

class TestBufferCommands : public QObject {
	Q_OBJECT

private slots:
	void testBufferCommands_CreateInfoListRemove();
	void testBufferCommands_CopyAndShare();
	void testBufferCommands_CursorAndEdit();
	void testBufferCommands_ReadSelection();
	void testBufferCommands_LoadAndSave();
	void testBufferCommands_ContextParameterAndReadOnly();
	void testPagedEditor_SharedBufferAccess();
	void testPagedDocument_AttachesDataBuffer();
	void testPagedDocument_DynamicDataBuffer();
	void testPagedDocument_OpenAndSaveBuffer();
	void testPagedDocument_SaveIntoBufferAndFile();
	void testPagedDocument_SaveIntoFileKeepsHistory();
	void testPagedDocument_SaveIntoBufferOnly();
	void testPagedDocument_RibbonMenus();
	void testBufferCommands_RespectWriterAccess();
};

void TestBufferCommands::testBufferCommands_CreateInfoListRemove() {
	// Given
	BufferCommandsTestController controller;
	auto global = controller.globalContext();

	// When: буфер создаётся командой
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("one\ntwo") },
			{ QStringLiteral("mime"), QStringLiteral("text/plain|application/json") } }),
		global));

	// Then: буфер оказался в контексте вызывающей стороны
	const auto buffer = global->buffer(QStringLiteral("doc"));
	QVERIFY(buffer);
	QCOMPARE(buffer->text(), QStringLiteral("one\ntwo"));
	QCOMPARE(buffer->lineCount(), 2);
	QCOMPARE(buffer->mimeTypes(), QStringList({ QStringLiteral("text/plain"),
		QStringLiteral("application/json") }));

	// info и list выполняются без ошибок
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("info") },
			{ QStringLiteral("name"), QStringLiteral("doc") } }), global));
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("list") } }), global));

	// When: содержимое заменяется и очищается
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("set-text") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("replaced") } }), global));
	QCOMPARE(global->buffer(QStringLiteral("doc"))->text(),
		QStringLiteral("replaced"));

	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("clear") },
			{ QStringLiteral("name"), QStringLiteral("doc") } }), global));
	QVERIFY(global->buffer(QStringLiteral("doc"))->isEmpty());

	// Then: удаление убирает буфер из контекста
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("remove") },
			{ QStringLiteral("name"), QStringLiteral("doc") } }), global));
	QVERIFY(!global->hasBuffer(QStringLiteral("doc")));

	// Повторное удаление — ошибка команды
	QVERIFY(!controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("remove") },
			{ QStringLiteral("name"), QStringLiteral("doc") } }), global));

	// Синтаксис консоли: экранированный перевод строки внутри кавычек
	QVERIFY(controller.commandProcessor()->execute(
		QStringLiteral("buffer action=create, name=dsl, text=\"one\\ntwo\""),
		global));
	const auto dsl = global->buffer(QStringLiteral("dsl"));
	QVERIFY(dsl);
	QCOMPARE(dsl->text(), QStringLiteral("one\ntwo"));
}

void TestBufferCommands::testBufferCommands_CopyAndShare() {
	// Given: буфер и отдельный контекст-получатель
	BufferCommandsTestController controller;
	auto global = controller.globalContext();
	auto other = global->createScopedContext(QStringLiteral("other"));
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("data") } }), global));

	// When: копия под новым именем
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("copy") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("target"), QStringLiteral("backup") } }), global));

	// Then: копия независима
	auto source = global->buffer(QStringLiteral("doc"));
	auto backup = global->buffer(QStringLiteral("backup"));
	QVERIFY(source);
	QVERIFY(backup);
	QVERIFY(source.get() != backup.get());
	backup->setText(QStringLiteral("changed"));
	QCOMPARE(source->text(), QStringLiteral("data"));

	// When: передача того же буфера по ссылке в другой контекст
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("share") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("target-context"), QStringLiteral(".other") },
			{ QStringLiteral("target"), QStringLiteral("doc") } }), global));

	// Then: это тот же shared_ptr, правка видна обоим контекстам
	auto shared = other->buffer(QStringLiteral("doc"));
	QVERIFY(shared);
	QCOMPARE(shared.get(), source.get());
	shared->setText(QStringLiteral("through-shared"));
	QCOMPARE(global->buffer(QStringLiteral("doc"))->text(),
		QStringLiteral("through-shared"));

	// Копия в другой контекст создаёт независимый буфер
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("copy") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("target-context"), QStringLiteral(".other") },
			{ QStringLiteral("target"), QStringLiteral("local") } }), global));
	const auto local = other->buffer(QStringLiteral("local"));
	QVERIFY(local);
	QVERIFY(local.get() != source.get());
	QCOMPARE(local->text(), source->text());
}

void TestBufferCommands::testBufferCommands_CursorAndEdit() {
	// Given: буфер из трёх строк и по курсору в начале каждой
	BufferCommandsTestController controller;
	auto global = controller.globalContext();
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("a\nbb\nccc") } }), global));

	QVERIFY(controller.runCommand(QStringLiteral("buffer-cursor"),
		args({ { QStringLiteral("action"), QStringLiteral("set") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("line"), QStringLiteral("0") },
			{ QStringLiteral("column"), QStringLiteral("0") } }), global));
	for (const QString& line : { QStringLiteral("1"), QStringLiteral("2") }) {
		QVERIFY(controller.runCommand(QStringLiteral("buffer-cursor"),
			args({ { QStringLiteral("action"), QStringLiteral("add") },
				{ QStringLiteral("name"), QStringLiteral("doc") },
				{ QStringLiteral("line"), line },
				{ QStringLiteral("column"), QStringLiteral("0") } }), global));
	}

	// When: все курсоры уходят в конец строки с выделением и вставляют текст
	QVERIFY(controller.runCommand(QStringLiteral("buffer-cursor"),
		args({ { QStringLiteral("action"), QStringLiteral("line-end") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("select"), QStringLiteral("true") } }), global));
	QVERIFY(controller.runCommand(QStringLiteral("buffer-edit"),
		args({ { QStringLiteral("action"), QStringLiteral("insert") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("X") } }), global));

	// Then: одна правка применилась ко всем курсорам
	const auto buffer = global->buffer(QStringLiteral("doc"));
	QVERIFY(buffer);
	QCOMPARE(buffer->text(), QStringLiteral("X\nX\nX"));
	QCOMPARE(buffer->cursorCount(), 3);

	// When: выделение всего буфера и чтение размера в переменную
	QVERIFY(controller.runCommand(QStringLiteral("buffer-cursor"),
		args({ { QStringLiteral("action"), QStringLiteral("select-all") },
			{ QStringLiteral("name"), QStringLiteral("doc") } }), global));
	QVERIFY(controller.runCommand(QStringLiteral("buffer-read"),
		args({ { QStringLiteral("action"), QStringLiteral("size") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("to"), QStringLiteral("size") } }), global));

	// Then
	QCOMPARE(global->variable(QStringLiteral("size")).toInt(), 5);

	// Перемещение в относительную позицию с выделением
	QVERIFY(controller.runCommand(QStringLiteral("buffer-cursor"),
		args({ { QStringLiteral("action"), QStringLiteral("set") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("line"), QStringLiteral("0") },
			{ QStringLiteral("column"), QStringLiteral("0") } }), global));
	QVERIFY(controller.runCommand(QStringLiteral("buffer-cursor"),
		args({ { QStringLiteral("action"), QStringLiteral("by") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("columns"), QStringLiteral("1") },
			{ QStringLiteral("select"), QStringLiteral("true") } }), global));
	QCOMPARE(buffer->selectionText(), QStringLiteral("X"));
}

void TestBufferCommands::testBufferCommands_ReadSelection() {
	// Given: выделение "bc" в первой строке
	BufferCommandsTestController controller;
	auto global = controller.globalContext();
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("abc\ndef") } }), global));
	QVERIFY(controller.runCommand(QStringLiteral("buffer-cursor"),
		args({ { QStringLiteral("action"), QStringLiteral("set") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("line"), QStringLiteral("0") },
			{ QStringLiteral("column"), QStringLiteral("3") },
			{ QStringLiteral("anchor-line"), QStringLiteral("0") },
			{ QStringLiteral("anchor-column"), QStringLiteral("1") } }), global));

	// When/Then: текст выделения в переменную
	QVERIFY(controller.runCommand(QStringLiteral("buffer-read"),
		args({ { QStringLiteral("action"), QStringLiteral("text") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("to"), QStringLiteral("value") } }), global));
	QCOMPARE(global->variable(QStringLiteral("value")).toString(),
		QStringLiteral("bc"));

	// Нативно как QStringList
	QVERIFY(controller.runCommand(QStringLiteral("buffer-read"),
		args({ { QStringLiteral("action"), QStringLiteral("lines") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("to"), QStringLiteral("rows") } }), global));
	QCOMPARE(global->variable(QStringLiteral("rows")).toStringList(),
		QStringList({ QStringLiteral("bc") }));

	// Весь буфер по all=true
	QVERIFY(controller.runCommand(QStringLiteral("buffer-read"),
		args({ { QStringLiteral("action"), QStringLiteral("text") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("all"), QStringLiteral("true") },
			{ QStringLiteral("to"), QStringLiteral("all") } }), global));
	QCOMPARE(global->variable(QStringLiteral("all")).toString(),
		QStringLiteral("abc\ndef"));

	// Выделение прочитано в другой буфер
	QVERIFY(controller.runCommand(QStringLiteral("buffer-read"),
		args({ { QStringLiteral("action"), QStringLiteral("into") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("target"), QStringLiteral("other") } }), global));
	const auto other = global->buffer(QStringLiteral("other"));
	QVERIFY(other);
	QCOMPARE(other->text(), QStringLiteral("bc"));
}

void TestBufferCommands::testBufferCommands_LoadAndSave() {
	// Given
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString sourcePath = dir.filePath(QStringLiteral("source.txt"));
	QVERIFY(writeTestFile(sourcePath, "one\ntwo"));

	BufferCommandsTestController controller;
	auto global = controller.globalContext();

	// When
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("load") },
			{ QStringLiteral("name"), QStringLiteral("file") },
			{ QStringLiteral("path"), sourcePath },
			{ QStringLiteral("encoding"), QStringLiteral("UTF-8") } }), global));

	// Then
	auto buffer = global->buffer(QStringLiteral("file"));
	QVERIFY(buffer);
	QCOMPARE(buffer->text(), QStringLiteral("one\ntwo"));
	QCOMPARE(buffer->path(), sourcePath);

	// When: дописывание и сохранение в другой файл
	QVERIFY(controller.runCommand(QStringLiteral("buffer-edit"),
		args({ { QStringLiteral("action"), QStringLiteral("append") },
			{ QStringLiteral("name"), QStringLiteral("file") },
			{ QStringLiteral("text"), QStringLiteral("\nthree") } }), global));
	QCOMPARE(buffer->text(), QStringLiteral("one\ntwo\nthree"));

	const QString targetPath = dir.filePath(QStringLiteral("target.txt"));
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("save") },
			{ QStringLiteral("name"), QStringLiteral("file") },
			{ QStringLiteral("path"), targetPath } }), global));

	QFile saved(targetPath);
	QVERIFY(saved.open(QIODevice::ReadOnly));
	QCOMPARE(QString::fromUtf8(saved.readAll()),
		QStringLiteral("one\ntwo\nthree"));
}

void TestBufferCommands::testBufferCommands_ContextParameterAndReadOnly() {
	// Given: контекст системных документов открыт только для чтения
	BufferCommandsTestController controller;
	controller.initSystemContexts();
	auto global = controller.globalContext();
	auto other = global->createScopedContext(QStringLiteral("other"));

	// When/Then: создание буфера в read-only контексте запрещено
	QVERIFY(!controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("context"), QStringLiteral(".documents") } }), global));
	QVERIFY(!global->documentsContext()->hasBuffer(QStringLiteral("doc")));

	// Буфер, созданный в явно указанном контексте, виден в нём
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("data") },
			{ QStringLiteral("context"), QStringLiteral(".other") } }), global));
	QVERIFY(other->hasBuffer(QStringLiteral("doc")));
	QVERIFY(!global->hasBuffer(QStringLiteral("doc")));

	// Буфер глобального контекста виден read-only контексту документов
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("shared") },
			{ QStringLiteral("text"), QStringLiteral("common") } }), global));
	QVERIFY(controller.runCommand(QStringLiteral("buffer-read"),
		args({ { QStringLiteral("action"), QStringLiteral("text") },
			{ QStringLiteral("name"), QStringLiteral("shared") },
			{ QStringLiteral("all"), QStringLiteral("true") },
			{ QStringLiteral("context"), QStringLiteral(".documents") } }), global));

	// Неизвестный namespace — ошибка команды
	QVERIFY(!controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("list") },
			{ QStringLiteral("context"), QStringLiteral(".missing") } }), global));
}

void TestBufferCommands::testPagedEditor_SharedBufferAccess() {
	// Given: общий буфер и первый редактор-писатель
	auto buffer = std::make_shared<ContextBuffer>(QStringLiteral("one\ntwo"));
	PagedTextEditor writer;
	QVERIFY(writer.attachBuffer(buffer));
	QVERIFY(writer.hasAttachedBuffer());
	QVERIFY(writer.hasBufferWriteAccess());
	QVERIFY(!writer.isReadOnly());
	QCOMPARE(writer.lineCount(), 2);
	QCOMPARE(writer.lineText(1), QStringLiteral("two"));

	// When: писатель правит общий буфер
	writer.setCursorPosition(0, 0);
	QVERIFY(writer.insertText(QStringLiteral("X\n")));
	QCOMPARE(buffer->text(), QStringLiteral("X\none\ntwo"));

	// Then: второй редактор получает только чтение
	PagedTextEditor reader;
	QVERIFY(reader.attachBuffer(buffer));
	QVERIFY(!reader.hasBufferWriteAccess());
	QVERIFY(reader.isReadOnly());
	QCOMPARE(reader.lineCount(), 3);
	QVERIFY(!reader.insertText(QStringLiteral("Y")));
	QCOMPARE(buffer->text(), QStringLiteral("X\none\ntwo"));

	// Правка писателя видна читателю без копирования данных
	writer.setCursorPosition(2, 3);
	QVERIFY(writer.insertText(QStringLiteral("!")));
	QCOMPARE(buffer->text(), QStringLiteral("X\none\ntwo!"));
	QCOMPARE(reader.lineCount(), 3);
	QCOMPARE(reader.lineText(2), QStringLiteral("two!"));

	// Писатель отдал доступ — читатель запрашивает его и становится писателем
	QVERIFY(writer.releaseBufferWriteAccess());
	QVERIFY(!writer.hasBufferWriteAccess());
	QVERIFY(reader.requestBufferWriteAccess());
	QVERIFY(reader.hasBufferWriteAccess());
	reader.setCursorPosition(0, 0);
	QVERIFY(reader.insertText(QStringLiteral("?")));
	QCOMPARE(buffer->text(), QStringLiteral("?X\none\ntwo!"));

	// Копирование в существующий буфер сохраняет сущность: редакторы не
	// теряют указатель на модель и получают новое содержимое.
	QVERIFY(reader.releaseBufferWriteAccess());
	ContextBuffer replacement(QStringLiteral("fresh\nline"));
	QVERIFY(buffer->assignFrom(replacement));
	QCOMPARE(buffer->text(), QStringLiteral("fresh\nline"));
	QCOMPARE(writer.lineText(0), QStringLiteral("fresh"));
	QCOMPARE(reader.lineText(1), QStringLiteral("line"));
}

void TestBufferCommands::testPagedDocument_AttachesDataBuffer() {
	// Given: в контексте-создателе есть буфер `data`
	BufferCommandsTestController controller;
	auto parent = controller.globalContext()->createScopedContext(
		QStringLiteral("docs"));
	auto buffer = std::make_shared<ContextBuffer>(QStringLiteral("alpha\nbeta"));
	QVERIFY(parent->setBuffer(QStringLiteral("data"), buffer));

	// When: документ создаётся в дочернем контексте
	auto firstContext = parent->createScopedContext(QStringLiteral("editor1"));
	PagedTextDocument first;
	first.setContext(firstContext);

	// Then: редактор подключён к общему буферу и пишет в него
	QVERIFY(first.editor()->hasAttachedBuffer());
	QVERIFY(first.editor()->hasBufferWriteAccess());
	QCOMPARE(first.editor()->lineCount(), 2);
	QCOMPARE(first.editor()->lineText(0), QStringLiteral("alpha"));

	first.editor()->setCursorPosition(1, 4);
	QVERIFY(first.editor()->insertText(QStringLiteral("!")));
	QCOMPARE(buffer->text(), QStringLiteral("alpha\nbeta!"));

	// Второй документ видит тот же буфер, но только для чтения
	auto secondContext = parent->createScopedContext(QStringLiteral("editor2"));
	PagedTextDocument second;
	second.setContext(secondContext);
	QVERIFY(second.editor()->hasAttachedBuffer());
	QVERIFY(!second.editor()->hasBufferWriteAccess());
	QVERIFY(second.editor()->isReadOnly());
	QCOMPARE(second.editor()->lineText(1), QStringLiteral("beta!"));

	// После передачи доступа второй документ может писать в общий буфер
	QVERIFY(first.editor()->releaseBufferWriteAccess());
	QVERIFY(second.editor()->requestBufferWriteAccess());
	QVERIFY(second.editor()->hasBufferWriteAccess());
	second.editor()->setCursorPosition(0, 0);
	QVERIFY(second.editor()->insertText(QStringLiteral("A")));
	QCOMPARE(buffer->text(), QStringLiteral("Aalpha\nbeta!"));
}

void TestBufferCommands::testPagedDocument_DynamicDataBuffer() {
	// Given: документ создан в контексте без буфера `data`
	BufferCommandsTestController controller;
	auto context = controller.globalContext()->createScopedContext(
		QStringLiteral("dynamic"));
	PagedTextDocument document;
	document.setContext(context);
	QVERIFY(!document.editor()->hasAttachedBuffer());
	QCOMPARE(document.editor()->lineCount(), 1);

	// When: буфер появляется в контексте позже
	auto buffer = std::make_shared<ContextBuffer>(
		QStringLiteral("dynamic\nbuffer"));
	QVERIFY(context->setBuffer(QStringLiteral("data"), buffer));

	// Then: документ подключился к нему как писатель
	QVERIFY(document.editor()->hasAttachedBuffer());
	QVERIFY(document.editor()->hasBufferWriteAccess());
	QCOMPARE(document.editor()->lineCount(), 2);
	QCOMPARE(document.editor()->lineText(0), QStringLiteral("dynamic"));

	// When: буфер убрали из контекста
	QVERIFY(context->removeBuffer(QStringLiteral("data")));

	// Then: документ вернулся к пустому собственному буферу
	QVERIFY(!document.editor()->hasAttachedBuffer());
	QCOMPARE(document.editor()->lineCount(), 1);
	QVERIFY(document.editor()->lineText(0).isEmpty());
}

void TestBufferCommands::testPagedDocument_OpenAndSaveBuffer() {
	// Given: два буфера в базовом контексте
	BufferCommandsTestController controller;
	auto parent = controller.globalContext()->createScopedContext(
		QStringLiteral("docs"));
	auto main = std::make_shared<ContextBuffer>(QStringLiteral("main"));
	auto other = std::make_shared<ContextBuffer>(QStringLiteral("other\nlines"));
	QVERIFY(parent->setBuffer(QStringLiteral("data"), main));
	QVERIFY(parent->setBuffer(QStringLiteral("other"), other));

	auto context = parent->createScopedContext(QStringLiteral("editor"));
	PagedTextDocument document;
	document.setContext(context);
	QVERIFY(document.editor()->hasAttachedBuffer());
	QCOMPARE(document.editor()->lineText(0), QStringLiteral("main"));

	// When: документ переключается на другой буфер
	QVERIFY(document.openBuffer(QStringLiteral("other")));

	// Then: старый буфер освобождён, новый доступен для записи
	QVERIFY(main->isWriteAccessFree());
	QVERIFY(document.editor()->hasBufferWriteAccess());
	QCOMPARE(document.editor()->lineText(0), QStringLiteral("other"));

	// When: содержимое сохраняется в новый буфер
	document.editor()->setCursorPosition(0, 0);
	QVERIFY(document.editor()->insertText(QStringLiteral("!")));
	QVERIFY(document.saveToBuffer(QStringLiteral("copy")));

	// Then: копия независима
	const auto copy = context->buffer(QStringLiteral("copy"));
	QVERIFY(copy);
	QCOMPARE(copy->text(), QStringLiteral("!other\nlines"));

	document.editor()->setCursorPosition(0, 0);
	QVERIFY(document.editor()->insertText(QStringLiteral("?")));
	QCOMPARE(copy->text(), QStringLiteral("!other\nlines"));
	QCOMPARE(other->text(), QStringLiteral("?!other\nlines"));
}

void TestBufferCommands::testPagedDocument_SaveIntoBufferAndFile() {
	// Given: буфер загружен из файла и подключён к документу
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString filePath = dir.filePath(QStringLiteral("shared.txt"));
	QVERIFY(writeTestFile(filePath, "one\ntwo"));

	BufferCommandsTestController controller;
	auto parent = controller.globalContext()->createScopedContext(
		QStringLiteral("docs"));
	auto shared = std::make_shared<ContextBuffer>();
	QString error;
	QVERIFY2(shared->loadFile(filePath, QStringLiteral("UTF-8"), &error),
		qPrintable(error));

	QVERIFY(parent->setBuffer(QStringLiteral("data"), shared));
	auto context = parent->createScopedContext(QStringLiteral("editor"));
	PagedTextDocument document;
	document.setContext(context);
	QVERIFY(document.editor()->hasAttachedBuffer());
	QCOMPARE(document.editor()->lineCount(), 2);

	// When: правим и сохраняем (у буфера есть path)
	document.editor()->setCursorPosition(1, 3);
	QVERIFY(document.editor()->insertText(QStringLiteral("!")));
	QCOMPARE(shared->text(), QStringLiteral("one\ntwo!"));
	QVERIFY(document.save());

	// Then: файл записан, документ отцепился от общего буфера
	QVERIFY(!document.editor()->hasAttachedBuffer());
	QFile saved(filePath);
	QVERIFY(saved.open(QIODevice::ReadOnly));
	QCOMPARE(QString::fromUtf8(saved.readAll()), QStringLiteral("one\ntwo!"));

	// Сам буфер остаётся в контексте, но становится чистым
	QCOMPARE(parent->buffer(QStringLiteral("data"))->text(),
		QStringLiteral("one\ntwo!"));
	QVERIFY(!parent->buffer(QStringLiteral("data"))->hasChanges());
}

void TestBufferCommands::testPagedDocument_SaveIntoFileKeepsHistory() {
	// Given: буфер загружен из файла и подключён к документу
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString filePath = dir.filePath(QStringLiteral("history.txt"));
	QVERIFY(writeTestFile(filePath, "one\ntwo"));

	BufferCommandsTestController controller;
	auto parent = controller.globalContext()->createScopedContext(
		QStringLiteral("docs"));
	auto shared = std::make_shared<ContextBuffer>();
	QString error;
	QVERIFY2(shared->loadFile(filePath, QStringLiteral("UTF-8"), &error),
		qPrintable(error));
	QVERIFY(parent->setBuffer(QStringLiteral("data"), shared));
	auto context = parent->createScopedContext(QStringLiteral("editor"));
	PagedTextDocument document;
	document.setContext(context);

	// When: правим и сохраняем в файл
	document.editor()->setCursorPosition(1, 3);
	QVERIFY(document.editor()->insertText(QStringLiteral("!")));
	QVERIFY(document.editor()->canUndo());
	QVERIFY(document.save());
	QTRY_VERIFY_WITH_TIMEOUT(!document.editor()->isIndexing(), 10000);

	// Then: после перехода на собственный буфер отмена всё ещё работает
	QVERIFY(!document.editor()->hasAttachedBuffer());
	QVERIFY(document.editor()->canUndo());
	QVERIFY(document.editor()->undo());
	QCOMPARE(document.editor()->lineText(1), QStringLiteral("two"));
	QVERIFY(document.editor()->redo());
	QCOMPARE(document.editor()->lineText(1), QStringLiteral("two!"));
}

void TestBufferCommands::testPagedDocument_SaveIntoBufferOnly() {
	// Given: документ на буфере без файла
	BufferCommandsTestController controller;
	auto context = controller.globalContext()->createScopedContext(
		QStringLiteral("buffer-only"));
	auto buffer = std::make_shared<ContextBuffer>(QStringLiteral("line"));
	QVERIFY(context->setBuffer(QStringLiteral("data"), buffer));
	PagedTextDocument document;
	document.setContext(context);
	QVERIFY(!document.editor()->isModified());

	// When: правим и сохраняем «в буфер»
	document.editor()->setCursorPosition(0, 4);
	QVERIFY(document.editor()->insertText(QStringLiteral("!")));
	QVERIFY(document.editor()->isModified());
	QVERIFY(document.isModified());
	QVERIFY(document.save());

	// Then: содержимое в буфере, связь сохранена, изменённость снята
	QVERIFY(document.editor()->hasAttachedBuffer());
	QCOMPARE(buffer->text(), QStringLiteral("line!"));
	QVERIFY(!document.editor()->isModified());
	QVERIFY(!document.isModified());

	// Новая правка снова делает документ изменённым
	QVERIFY(document.editor()->insertText(QStringLiteral("?")));
	QVERIFY(document.editor()->isModified());
}

void TestBufferCommands::testPagedDocument_RibbonMenus() {
	// Given: документ на буфере контекста
	BufferCommandsTestController controller;
	auto context = controller.globalContext()->createScopedContext(
		QStringLiteral("menus"));
	QVERIFY(context->setBuffer(QStringLiteral("data"),
		std::make_shared<ContextBuffer>(QStringLiteral("text"))));
	PagedTextDocument document;
	document.setContext(context);

	// Then: у кнопок открытия и сохранения есть меню
	auto* openButton = document.findChild<RibbonButton*>(
		QStringLiteral("PagedOpenButton"));
	QVERIFY(openButton);
	auto* openMenu = document.findChild<QMenu*>(QStringLiteral("PagedOpenMenu"));
	QVERIFY(openMenu);
	QCOMPARE(openButton->mainButton()->menu(), openMenu);

	auto* unfoldAll = document.findChild<RibbonButton*>(
		QStringLiteral("PagedUnfoldAllButton"));
	QVERIFY(unfoldAll);

	auto* saveButton = document.findChild<RibbonButton*>(
		QStringLiteral("PagedSaveButton"));
	QVERIFY(saveButton);
	auto* saveMenu = document.findChild<QMenu*>(QStringLiteral("PagedSaveMenu"));
	QVERIFY(saveMenu);
	QCOMPARE(saveButton->mainButton()->menu(), saveMenu);

	// Меню «Открыть» строится перед показом и содержит буфер `data`
	openMenu->aboutToShow();
	QCOMPARE(openMenu->actions().size(), 3);
	QVERIFY(openMenu->actions().at(1)->text().contains(QStringLiteral("заново")));
	const auto bufferMenu = openMenu->actions().at(2)->menu();
	QVERIFY(bufferMenu);
	QVERIFY(!bufferMenu->actions().isEmpty());
	QCOMPARE(bufferMenu->actions().first()->text(), QStringLiteral("data"));

	// Меню «Сохранить» содержит «Сохранить как…» и «Сохранить в другой буфер…»
	QCOMPARE(saveMenu->actions().size(), 2);
	QVERIFY(saveMenu->actions().at(0)->text().contains(QStringLiteral("как")));
	QVERIFY(saveMenu->actions().at(1)->text().contains(QStringLiteral("буфер")));

	// Кнопки доступа видны только при подключении к буферу
	auto* request = document.findChild<RibbonButton*>(
		QStringLiteral("PagedRequestWriteAccessButton"));
	auto* release = document.findChild<RibbonButton*>(
		QStringLiteral("PagedReleaseWriteAccessButton"));
	QVERIFY(request);
	QVERIFY(release);
	// Документ — писатель: видна и доступна только «Вернуть буфер».
	QVERIFY(request->isHidden());
	QVERIFY(!release->isHidden());
	QVERIFY(release->isEnabled());

	// После возврата буфера роли меняются.
	QVERIFY(document.editor()->releaseBufferWriteAccess());
	QVERIFY(!request->isHidden());
	QVERIFY(request->isEnabled());
	QVERIFY(release->isHidden());
}

void TestBufferCommands::testBufferCommands_RespectWriterAccess() {
	// Given: буфер занят редактором-писателем
	BufferCommandsTestController controller;
	auto global = controller.globalContext();
	QVERIFY(controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("abc") } }), global));
	auto buffer = global->buffer(QStringLiteral("doc"));
	QVERIFY(buffer);

	PagedTextEditor writer;
	QVERIFY(writer.attachBuffer(buffer));
	QVERIFY(writer.hasBufferWriteAccess());

	// When/Then: команда не может править занятый буфер
	QVERIFY(!controller.runCommand(QStringLiteral("buffer-edit"),
		args({ { QStringLiteral("action"), QStringLiteral("insert") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("X") } }), global));
	QVERIFY(!controller.runCommand(QStringLiteral("buffer"),
		args({ { QStringLiteral("action"), QStringLiteral("set-text") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("new") } }), global));
	QCOMPARE(buffer->text(), QStringLiteral("abc"));

	// When: писатель отдал доступ — команда получает его и правит буфер
	QVERIFY(writer.releaseBufferWriteAccess());
	QVERIFY(controller.runCommand(QStringLiteral("buffer-edit"),
		args({ { QStringLiteral("action"), QStringLiteral("insert") },
			{ QStringLiteral("name"), QStringLiteral("doc") },
			{ QStringLiteral("text"), QStringLiteral("X") } }), global));
	QCOMPARE(buffer->text(), QStringLiteral("Xabc"));
	QCOMPARE(writer.lineText(0), QStringLiteral("Xabc"));
}

QTEST_MAIN(TestBufferCommands)
#include "test_buffer_commands.moc"
