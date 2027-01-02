#include "test_command.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <memory>

namespace {

/// Контроллер без команд: для тестов дерева контекстов и буферов.
class BufferTestCommandController : public CommandController {
public:
	BufferTestCommandController() : CommandController(nullptr, nullptr) {
	}
	~BufferTestCommandController() override = default;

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

bool writeBufferFile(const QString& path, const QByteArray& data) {
	QFile file(path);
	return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

/// Наблюдатель общего буфера: считает уведомления для тестов.
class CountingBufferObserver final : public IPagedTextBufferObserver {
public:
	int changed = 0;
	int accessChanged = 0;

	void pagedTextBufferChanged() override {
		changed++;
	}

	void pagedTextBufferAccessChanged() override {
		accessChanged++;
	}
};

QVector<ContextBufferCursor> carets(
	std::initializer_list<QPair<int, int>> positions) {
	QVector<ContextBufferCursor> result;
	for (const auto& position : positions) {
		result.append(ContextBufferCursor::caret(position.first, position.second));
	}
	return result;
}

} // namespace

void TestEngine::testContextBuffer_TextMetrics() {
	// Given: пустой буфер
	ContextBuffer buffer;
	QVERIFY(buffer.isEmpty());
	QCOMPARE(buffer.lineCount(), 1);
	QCOMPARE(buffer.lineAt(0), QString());
	QCOMPARE(buffer.cursorCount(), 1);
	QCOMPARE(buffer.cursors().first().line, 0);
	QCOMPARE(buffer.cursors().first().column, 0);
	QCOMPARE(buffer.mimeTypes(), QStringList({ QStringLiteral("text/plain") }));

	// When
	QVERIFY(buffer.setText(QStringLiteral("one\ntwo\nthree")));

	// Then
	QVERIFY(!buffer.isEmpty());
	QCOMPARE(buffer.lineCount(), 3);
	QCOMPARE(buffer.lineAt(0), QStringLiteral("one"));
	QCOMPARE(buffer.lineAt(1), QStringLiteral("two"));
	QCOMPARE(buffer.lineAt(2), QStringLiteral("three"));
	QCOMPARE(buffer.text(), QStringLiteral("one\ntwo\nthree"));
	QCOMPARE(buffer.characterCount(), 13);
	QCOMPARE(buffer.maxLineLength(), 5);
	QCOMPARE(buffer.lines(), QStringList({ QStringLiteral("one"),
		QStringLiteral("two"), QStringLiteral("three") }));
	QCOMPARE(buffer.lines(1), QStringList({ QStringLiteral("two"),
		QStringLiteral("three") }));
	QCOMPARE(buffer.lines(0, 2), QStringList({ QStringLiteral("one"),
		QStringLiteral("two") }));

	// Очистка оставляет одну пустую строку.
	QVERIFY(buffer.clear());
	QVERIFY(buffer.isEmpty());
	QCOMPARE(buffer.lineCount(), 1);
}

void TestEngine::testContextBuffer_MimeTypes() {
	// Given
	ContextBuffer buffer;
	buffer.setMimeTypes({ QStringLiteral(" text/plain "),
		QStringLiteral("text/plain"), QStringLiteral("application/json") });

	// Then: набор нормализован, дубликаты без учёта регистра убраны
	QCOMPARE(buffer.mimeTypes(), QStringList({ QStringLiteral("text/plain"),
		QStringLiteral("application/json") }));
	QVERIFY(buffer.hasMimeType(QStringLiteral("APPLICATION/JSON")));
	QVERIFY(!buffer.hasMimeType(QStringLiteral("text/html")));
	QCOMPARE(buffer.mimeTypeString(),
		QStringLiteral("text/plain, application/json"));
}

void TestEngine::testContextBuffer_CursorMovesAndSelection() {
	// Given
	ContextBuffer buffer(QStringLiteral("one\ntwo\nthree"));
	buffer.setCursors(carets({ { 1, 1 } }));

	// When/Then: в конец и в начало строки
	QVERIFY(buffer.moveCursorsToLineEnd());
	QCOMPARE(buffer.cursors().first().line, 1);
	QCOMPARE(buffer.cursors().first().column, 3);
	QVERIFY(buffer.moveCursorsToLineStart());
	QCOMPARE(buffer.cursors().first().column, 0);

	// Конкретная позиция и относительное смещение
	QVERIFY(buffer.moveCursorsTo(2, 2));
	QCOMPARE(buffer.cursors().first().line, 2);
	QCOMPARE(buffer.cursors().first().column, 2);
	QVERIFY(buffer.moveCursorsBy(-1, 1));
	QCOMPARE(buffer.cursors().first().line, 1);
	QCOMPARE(buffer.cursors().first().column, 3);

	// Перемещение с сохранением якоря создаёт выделение
	buffer.setCursors(carets({ { 0, 1 } }));
	QVERIFY(buffer.moveCursorsToLineEnd(true));
	QVERIFY(buffer.hasSelection());
	QCOMPARE(buffer.selectionSize(), 2);
	QCOMPARE(buffer.selectionText(), QStringLiteral("ne"));
	QCOMPARE(buffer.selectionLines(), QStringList({ QStringLiteral("ne") }));

	// Выделение всего буфера одним курсором
	QVERIFY(buffer.selectAll());
	QCOMPARE(buffer.cursorCount(), 1);
	QCOMPARE(buffer.selectionSize(), 13);
	QCOMPARE(buffer.selectionText(), buffer.text());
}

void TestEngine::testContextBuffer_MultiCursorSelection() {
	// Given: по курсору в начале первой и второй строки
	ContextBuffer buffer(QStringLiteral("one\ntwo\nthree"));
	buffer.setCursors(carets({ { 0, 0 }, { 1, 0 } }));

	// When: оба курсора смещаются на два символа с выделением
	QVERIFY(buffer.moveCursorsBy(0, 2, true));

	// Then: чтение идёт относительно всех курсоров
	QCOMPARE(buffer.cursorCount(), 2);
	QCOMPARE(buffer.selectionSize(), 4);
	QCOMPARE(buffer.selectionText(), QStringLiteral("on\ntw"));
	QCOMPARE(buffer.selectionLines(), QStringList({ QStringLiteral("on"),
		QStringLiteral("tw") }));
	QCOMPARE(buffer.selectionTexts(),
		QVector<QString>({ QStringLiteral("on"), QStringLiteral("tw") }));

	// Чтение выделения в другой буфер
	ContextBuffer target;
	QVERIFY(buffer.copySelectionTo(target));
	QCOMPARE(target.text(), QStringLiteral("on\ntw"));
}

void TestEngine::testContextBuffer_MultiCursorEdit() {
	// Given: по курсору на каждой строке, всё содержимое выделено
	ContextBuffer buffer(QStringLiteral("a\nbb\nccc"));
	buffer.setCursors(carets({ { 0, 0 }, { 1, 0 }, { 2, 0 } }));
	QVERIFY(buffer.moveCursorsToLineEnd(true));

	// When: одна вставка заменяет все выделения
	QVERIFY(buffer.insertText(QStringLiteral("-")));

	// Then
	QCOMPARE(buffer.text(), QStringLiteral("-\n-\n-"));
	QCOMPARE(buffer.cursorCount(), 3);
	for (const ContextBufferCursor& cursor : buffer.cursors()) {
		QVERIFY(!cursor.hasSelection());
		QCOMPARE(cursor.column, 1);
	}

	// Удаление выделений на двух курсорах
	buffer.setCursors(carets({ { 0, 0 }, { 2, 0 } }));
	QVERIFY(buffer.moveCursorsToLineEnd(true));
	QVERIFY(buffer.deleteSelection());
	// Удалено содержимое первой и третьей строк: остались пустые строки.
	QCOMPARE(buffer.text(), QStringLiteral("\n-\n"));
}

void TestEngine::testContextBuffer_ReplaceRangeAndDelete() {
	// Given
	ContextBuffer buffer(QStringLiteral("hello world"));
	buffer.setCursors(carets({ { 0, 1 } }));

	// When/Then: удаление «вперёд» и «назад» как клавишами
	QVERIFY(buffer.deleteAtCursors(false));
	QCOMPARE(buffer.text(), QStringLiteral("hllo world"));
	QVERIFY(buffer.deleteAtCursors(true));
	QCOMPARE(buffer.text(), QStringLiteral("llo world"));

	// Замена диапазона
	QVERIFY(buffer.replaceRange(0, 4, 0, 9, QStringLiteral("there")));
	QCOMPARE(buffer.text(), QStringLiteral("llo there"));
}

void TestEngine::testContextBuffer_CloneIsIndependent() {
	// Given
	auto source = std::make_shared<ContextBuffer>(QStringLiteral("abc"));
	source->setMimeTypes({ QStringLiteral("text/plain"),
		QStringLiteral("application/json") });
	QVERIFY(source->setCursors(carets({ { 0, 2 } })));

	// When
	const auto copy = source->clone();

	// Then: копия независима, но повторяет данные, mime и курсоры
	QVERIFY(copy);
	QVERIFY(copy.get() != source.get());
	QCOMPARE(copy->text(), QStringLiteral("abc"));
	QCOMPARE(copy->mimeTypes(), source->mimeTypes());
	QCOMPARE(copy->cursorCount(), 1);
	QCOMPARE(copy->cursors().first().column, 2);

	QVERIFY(copy->setText(QStringLiteral("xyz")));
	QCOMPARE(copy->text(), QStringLiteral("xyz"));
	QCOMPARE(source->text(), QStringLiteral("abc"));
}

void TestEngine::testContextBuffer_LoadAndSaveFile() {
	// Given
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString sourcePath = dir.filePath(QStringLiteral("source.txt"));
	QVERIFY(writeBufferFile(sourcePath, "first\nsecond\n"));

	// When
	ContextBuffer buffer;
	QString error;
	QVERIFY2(buffer.loadFile(sourcePath, QStringLiteral("UTF-8"), &error),
		qPrintable(error));

	// Then: файл не загружен целиком, но строки и факты доступны
	QCOMPARE(buffer.path(), sourcePath);
	QVERIFY(buffer.hasFile());
	QCOMPARE(buffer.encoding(), QStringLiteral("UTF-8"));
	QCOMPARE(buffer.lineCount(), 3);
	QCOMPARE(buffer.lineAt(0), QStringLiteral("first"));
	QCOMPARE(buffer.lineAt(1), QStringLiteral("second"));
	QCOMPARE(buffer.lineAt(2), QString());

	// Правка и сохранение в другой файл
	QVERIFY(buffer.setCursors(carets({ { 0, 0 } })));
	QVERIFY(buffer.insertText(QStringLiteral("X")));
	const QString targetPath = dir.filePath(QStringLiteral("target.txt"));
	QVERIFY2(buffer.saveFile(targetPath, &error), qPrintable(error));

	QFile saved(targetPath);
	QVERIFY(saved.open(QIODevice::ReadOnly));
	QCOMPARE(QString::fromUtf8(saved.readAll()),
		QStringLiteral("Xfirst\nsecond\n"));
}

void TestEngine::testContext_BuffersLazyMode() {
	// Given: буфер в базовом контексте
	auto controller = std::make_unique<BufferTestCommandController>();
	auto parent = controller->globalContext()->createScopedContext(
		QStringLiteral("buffers"));
	auto shared = std::make_shared<ContextBuffer>(QStringLiteral("base"));
	QVERIFY(parent->setBuffer(QStringLiteral("shared"), shared));

	// When: дочерний контекст читает базовый буфер по ссылке
	auto child = parent->createScopedContext(QStringLiteral("child"));
	QCOMPARE(child->buffer(QStringLiteral("shared")).get(), shared.get());
	QVERIFY(child->hasBuffer(QStringLiteral("shared")));
	QCOMPARE(child->bufferNames(),
		QStringList({ QStringLiteral("shared") }));

	// When: запись создаёт собственный буфер (Lazy), база не меняется
	auto replacement = std::make_shared<ContextBuffer>(QStringLiteral("child"));
	QVERIFY(child->setBuffer(QStringLiteral("shared"), replacement));

	// Then
	QCOMPARE(child->buffer(QStringLiteral("shared")).get(), replacement.get());
	QCOMPARE(parent->buffer(QStringLiteral("shared")).get(), shared.get());
	QCOMPARE(parent->buffer(QStringLiteral("shared"))->text(),
		QStringLiteral("base"));
}

void TestEngine::testContext_BuffersMutableMode() {
	// Given
	auto controller = std::make_unique<BufferTestCommandController>();
	auto parent = controller->globalContext()->createScopedContext(
		QStringLiteral("buffers"));
	auto shared = std::make_shared<ContextBuffer>(QStringLiteral("base"));
	QVERIFY(parent->setBuffer(QStringLiteral("shared"), shared));
	auto child = parent->createScopedContext(QStringLiteral("child"));
	child->setVariablesMode(CommandContext::VariablesMode::Mutable);

	// When
	auto replacement = std::make_shared<ContextBuffer>(QStringLiteral("shared"));
	QVERIFY(child->setBuffer(QStringLiteral("shared"), replacement));

	// Then: запись попала в базовый контекст
	QCOMPARE(parent->buffer(QStringLiteral("shared")).get(), replacement.get());
	QCOMPARE(parent->buffer(QStringLiteral("shared"))->text(),
		QStringLiteral("shared"));
}

void TestEngine::testContext_BuffersReadOnlyMode() {
	// Given
	auto controller = std::make_unique<BufferTestCommandController>();
	auto parent = controller->globalContext()->createScopedContext(
		QStringLiteral("buffers"));
	auto shared = std::make_shared<ContextBuffer>(QStringLiteral("base"));
	QVERIFY(parent->setBuffer(QStringLiteral("shared"), shared));
	auto child = parent->createScopedContext(QStringLiteral("child"));
	child->setVariablesMode(CommandContext::VariablesMode::ReadOnly);

	// When/Then: запись запрещена, чтение доступно
	QCOMPARE(child->setBuffer(QStringLiteral("shared"),
		std::make_shared<ContextBuffer>(QStringLiteral("new"))), false);
	QCOMPARE(child->removeBuffer(QStringLiteral("shared")), false);
	QCOMPARE(child->buffer(QStringLiteral("shared")).get(), shared.get());
	QCOMPARE(parent->buffer(QStringLiteral("shared"))->text(),
		QStringLiteral("base"));
}

void TestEngine::testContext_BuffersAtomicMode() {
	// Given: контекст с буфером в базе
	auto controller = std::make_unique<BufferTestCommandController>();
	auto parent = controller->globalContext()->createScopedContext(
		QStringLiteral("buffers"));
	auto shared = std::make_shared<ContextBuffer>(QStringLiteral("base"));
	QVERIFY(parent->setBuffer(QStringLiteral("shared"), shared));

	// When: переключение в Atomic даёт собственную копию
	auto child = parent->createScopedContext(QStringLiteral("child"));
	child->setVariablesMode(CommandContext::VariablesMode::Atomic);
	auto isolated = child->buffer(QStringLiteral("shared"));
	QVERIFY(isolated);
	QVERIFY(isolated.get() != shared.get());
	QCOMPARE(isolated->text(), QStringLiteral("base"));

	// Then: правки базы копию не меняют
	shared->setText(QStringLiteral("changed"));
	QCOMPARE(child->buffer(QStringLiteral("shared"))->text(),
		QStringLiteral("base"));

	// И правка копии не меняет базу
	isolated->setText(QStringLiteral("copy"));
	QCOMPARE(parent->buffer(QStringLiteral("shared"))->text(),
		QStringLiteral("changed"));
}

void TestEngine::testContext_BuffersCopy() {
	// Given
	auto controller = std::make_unique<BufferTestCommandController>();
	auto parent = controller->globalContext()->createScopedContext(
		QStringLiteral("buffers"));
	auto source = std::make_shared<ContextBuffer>(QStringLiteral("data"));
	source->setMimeTypes({ QStringLiteral("application/json") });
	QVERIFY(parent->setBuffer(QStringLiteral("source"), source));

	// When: копия под новым именем
	QVERIFY(parent->copyBuffer(QStringLiteral("source"),
		QStringLiteral("copy")));

	// Then: копия независима и повторяет mime-типы
	auto copy = parent->buffer(QStringLiteral("copy"));
	QVERIFY(copy);
	QVERIFY(copy.get() != source.get());
	QCOMPARE(copy->text(), QStringLiteral("data"));
	QCOMPARE(copy->mimeTypes(), QStringList({ QStringLiteral("application/json") }));

	copy->setText(QStringLiteral("changed"));
	QCOMPARE(source->text(), QStringLiteral("data"));

	// Копирование в собственное существующее имя обновляет буфер на месте:
	// ссылки владельцев (и подключённые редакторы) сохраняются.
	auto previous = std::make_shared<ContextBuffer>(QStringLiteral("previous"));
	QVERIFY(parent->setBuffer(QStringLiteral("copy"), previous));
	QVERIFY(parent->copyBuffer(QStringLiteral("source"),
		QStringLiteral("copy")));
	QCOMPARE(parent->buffer(QStringLiteral("copy")).get(), previous.get());
	QCOMPARE(previous->text(), QStringLiteral("data"));
	QCOMPARE(previous->mimeTypes(),
		QStringList({ QStringLiteral("application/json") }));

	// Неизвестный источник — отказ
	QVERIFY(!parent->copyBuffer(QStringLiteral("missing"),
		QStringLiteral("another")));

	// Копия унаследованного буфера остаётся собственной записью ребёнка
	auto child = parent->createScopedContext(QStringLiteral("child"));
	QVERIFY(child->copyBuffer(QStringLiteral("source"), QStringLiteral("local")));
	QVERIFY(child->buffer(QStringLiteral("local")));
	QVERIFY(!parent->hasBuffer(QStringLiteral("local")));
}

void TestEngine::testContext_BuffersMimeTypesAndRemove() {
	// Given
	auto controller = std::make_unique<BufferTestCommandController>();
	auto parent = controller->globalContext()->createScopedContext(
		QStringLiteral("buffers"));
	auto buffer = std::make_shared<ContextBuffer>(QStringLiteral("data"));
	QVERIFY(parent->setBuffer(QStringLiteral("doc"), buffer));

	// When: дочерний контекст меняет mime-типы общего буфера
	auto child = parent->createScopedContext(QStringLiteral("child"));
	QSignalSpy changed(child.get(), &CommandContext::bufferChanged);
	QVERIFY(child->setBufferMimeTypes(QStringLiteral("doc"),
		{ QStringLiteral("text/plain"), QStringLiteral("application/json") }));

	// Then: набор виден всем владельцам буфера
	QCOMPARE(parent->bufferMimeTypes(QStringLiteral("doc")),
		QStringList({ QStringLiteral("text/plain"),
			QStringLiteral("application/json") }));
	QCOMPARE(parent->bufferMimeType(QStringLiteral("doc")),
		QStringLiteral("text/plain, application/json"));
	QCOMPARE(changed.count(), 1);

	// Удаление: только собственный буфер
	QVERIFY(!child->removeBuffer(QStringLiteral("doc")));
	QVERIFY(parent->removeBuffer(QStringLiteral("doc")));
	QVERIFY(!parent->hasBuffer(QStringLiteral("doc")));
	QVERIFY(!parent->removeBuffer(QStringLiteral("doc")));
}

void TestEngine::testContext_BuffersEventFired() {
	// Given
	auto controller = std::make_unique<BufferTestCommandController>();
	auto context = controller->globalContext()->createScopedContext(
		QStringLiteral("buffers"));
	QSignalSpy changed(context.get(), &CommandContext::bufferChanged);

	// When
	QVERIFY(context->setBuffer(QStringLiteral("doc"),
		std::make_shared<ContextBuffer>(QStringLiteral("data"))));

	// Then
	QCOMPARE(changed.count(), 1);
	QCOMPARE(changed.at(0).at(0).toString(), QStringLiteral(".buffers"));
	QCOMPARE(changed.at(0).at(1).toString(), QStringLiteral("doc"));
}

void TestEngine::testContextBuffer_WriteAccessSingleWriter() {
	// Given: общий буфер и два разных владельца
	ContextBuffer buffer(QStringLiteral("data"));
	int first = 0;
	int second = 0;

	// When/Then: эксклюзивный доступ получает только первый
	QVERIFY(buffer.requestWriteAccess(&first));
	QVERIFY(buffer.hasWriteAccess(&first));
	QCOMPARE(buffer.writeAccessOwner(), static_cast<const void*>(&first));
	QVERIFY(!buffer.isWriteAccessFree());
	QVERIFY(!buffer.requestWriteAccess(&second));
	QVERIFY(!buffer.hasWriteAccess(&second));

	// Повторный запрос тем же владельцем не отбирает доступ
	QVERIFY(buffer.requestWriteAccess(&first));
	QVERIFY(buffer.hasWriteAccess(&first));

	// Чужой не может освободить доступ
	QVERIFY(!buffer.releaseWriteAccess(&second));
	QVERIFY(buffer.hasWriteAccess(&first));

	// Писатель отдал доступ — его может запросить другой
	QVERIFY(buffer.releaseWriteAccess(&first));
	QVERIFY(buffer.isWriteAccessFree());
	QVERIFY(buffer.requestWriteAccess(&second));
	QVERIFY(buffer.hasWriteAccess(&second));
	QVERIFY(!buffer.hasWriteAccess(&first));
	QVERIFY(buffer.releaseWriteAccess(&second));
}

void TestEngine::testContextBuffer_ObserversSeeChanges() {
	// Given
	ContextBuffer buffer(QStringLiteral("abc"));
	CountingBufferObserver observer;
	buffer.addObserver(&observer);
	int owner = 0;
	const quint64 baseRevision = buffer.revision();

	// When: правки через API и уведомление писателя
	QVERIFY(buffer.insertText(QStringLiteral("X")));
	QCOMPARE(buffer.revision(), baseRevision + 1);
	QCOMPARE(observer.changed, 1);

	QVERIFY(buffer.setText(QStringLiteral("other")));
	QCOMPARE(observer.changed, 2);
	QVERIFY(buffer.revision() > baseRevision + 1);

	QVERIFY(buffer.requestWriteAccess(&owner));
	QVERIFY(buffer.releaseWriteAccess(&owner));
	QCOMPARE(observer.accessChanged, 2);

	// После отписки уведомления не приходят
	buffer.removeObserver(&observer);
	QVERIFY(buffer.insertText(QStringLiteral("!")));
	QCOMPARE(observer.changed, 2);
}
