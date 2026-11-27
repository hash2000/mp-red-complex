#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_context/context_buffer.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Resources/resources.h"

#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"

#include "Content/TextEditorModule/commands/buffer_command.h"
#include "Content/TextEditorModule/commands/buffer_cursor_command.h"
#include "Content/TextEditorModule/commands/buffer_edit_command.h"
#include "Content/TextEditorModule/commands/buffer_read_command.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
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
