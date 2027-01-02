#pragma once
#include "Libs/DataStream/paged_text/i_paged_text_buffer.h"

#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

class PagedDocumentBuffer;
class IPagedSpillStore;

/// Курсор буфера контекста: каретка и якорь выделения.
///
/// Курсор не привязан к виджету: набор одновременно действующих курсоров
/// хранится в самом буфере, а операции правки и чтения выполняются сразу
/// для всех курсоров набора.
struct ContextBufferCursor {
	int line = 0;
	int column = 0;
	int anchorLine = 0;
	int anchorColumn = 0;

	/// Курсор без выделения.
	static ContextBufferCursor caret(int line, int column);
	/// Курсор с выделением от якоря до каретки.
	static ContextBufferCursor selection(int anchorLine, int anchorColumn,
		int line, int column);

	bool hasSelection() const;
	/// Нормализованный диапазон выделения (начало не позже конца).
	void normalized(int& startLine, int& startColumn,
		int& endLine, int& endColumn) const;

	bool operator==(const ContextBufferCursor& other) const;
	bool operator!=(const ContextBufferCursor& other) const;
};

/// Именованный текстовый буфер контекста.
///
/// Буфер — самостоятельная сущность: CommandContext хранит его по имени и
/// передаёт между контекстами по ссылке (`std::shared_ptr`), поэтому правка
/// в одном контексте видна всем, кто держит тот же буфер. Независимая копия
/// создаётся `clone()` (см. CommandContext::copyBuffer).
///
/// Данные хранит страничная модель PagedDocumentBuffer, поэтому буфер
/// рассчитан на большие тексты: файл не загружается целиком, изменённые
/// страницы живут в памяти и при необходимости выгружаются в файл подкачки.
///
/// Все операции с курсорами и правки выполняются сразу для всех курсоров
/// набора — как многокурсорный режим PagedTextEditor. На одной строке
/// хранится не больше одного курсора; пустой набор заменяется одним
/// курсором в начале буфера (курсор есть всегда, как в редакторе).
///
/// Буфер реализует IPagedTextBuffer: редактор получает его от документа
/// и работает с общим содержимым, не зная о CommandContext. Права доступа —
/// один писатель, много читателей; писатель получает их через
/// requestWriteAccess().
class ContextBuffer : public IPagedTextBuffer {
public:
	/// Пустой буфер: одна пустая строка, курсор в начале и mime-тип
	/// `text/plain`.
	ContextBuffer();
	explicit ContextBuffer(const QString& text);
	~ContextBuffer() override;

	// ------------------------------------------------------------------ mime
	/// Набор mime-типов содержимого. Хранится в самом буфере: контексты,
	/// держащие один буфер, видят один набор, и дочерний контекст может его
	/// изменить.
	QStringList mimeTypes() const;
	void setMimeTypes(const QStringList& mimeTypes);
	bool hasMimeType(const QString& mimeType) const;
	/// Набор через запятую — представление, принятое у переменных контекста.
	QString mimeTypeString() const;

	// ------------------------------------------------------------------ данные
	bool isEmpty() const;
	int lineCount() const;
	int maxLineLength() const;
	/// Число символов: сумма длин строк и переводов строк между ними.
	int characterCount() const;
	QString lineAt(int line) const;
	/// Строки [fromLine, fromLine + count); count < 0 — до конца буфера.
	QStringList lines(int fromLine = 0, int count = -1) const;
	/// Весь текст; строки разделены '\n'.
	QString text() const;
	/// Заменить всё содержимое и сбросить курсоры в начало.
	bool setText(const QString& text);
	/// Заменить диапазон (логическая строка и колонка в символах).
	bool replaceRange(int startLine, int startColumn, int endLine, int endColumn,
		const QString& text);
	/// Очистить содержимое, оставив одну пустую строку.
	bool clear();

	/// Файл-источник: если буфер создан через loadFile(), это его путь.
	QString path() const override;
	bool hasFile() const;
	QString encoding() const override;
	/// Есть ли несохранённые изменения (изменённые страницы модели).
	bool hasChanges() const;
	int changedPageCount() const;
	/// Загрузить файл построчно через индекс (файл не читается целиком).
	/// false — файл недоступен, индекс не построен или кодировка неизвестна.
	bool loadFile(const QString& path, const QString& encoding, QString* error);
	/// Сохранить содержимое в файл; кодировка и перевод строки — как у
	/// источника (для буфера без файла — UTF-8 и перевод строки платформы).
	bool saveFile(const QString& path, QString* error);

	// ------------------------------------------------- IPagedTextBuffer
	PagedDocumentBuffer* document() override;
	const PagedDocumentBuffer* document() const override;
	qint64 fileSize() const override;
	quint64 revision() const override;
	void notifyChanged() override;

	bool requestWriteAccess(const void* owner) override;
	bool releaseWriteAccess(const void* owner) override;
	bool hasWriteAccess(const void* owner) const override;
	bool isWriteAccessFree() const override;
	const void* writeAccessOwner() const override;

	void addObserver(IPagedTextBufferObserver* observer) override;
	void removeObserver(IPagedTextBufferObserver* observer) override;

	/// Записать содержимое и переиндексировать файл: изменённые страницы
	/// становятся чистыми, path() указывает на записанный файл.
	bool saveTo(const QString& path, QString* error,
		const std::function<QString(const QString&)>& lineTransform = {}) override;

	// --------------------------------------------------------------- курсоры
	int cursorCount() const;
	QVector<ContextBufferCursor> cursors() const;
	/// Заменить набор курсоров. Позиции ограничиваются границами буфера,
	/// на строке остаётся последний курсор, пустой набор — один курсор
	/// в начале.
	bool setCursors(const QVector<ContextBufferCursor>& cursors);
	/// Добавить курсор или переместить существующий курсор этой строки.
	/// anchorLine < 0 — курсор без выделения.
	bool addCursor(int line, int column, int anchorLine = -1, int anchorColumn = -1);
	/// Удалить курсор строки. Последний курсор не удаляется: он остаётся
	/// в начале буфера.
	bool removeCursorAtLine(int line);
	/// Сбросить набор к одному курсору в начале.
	bool clearCursors();

	/// Переместить все курсоры в начало их строк.
	bool moveCursorsToLineStart(bool keepAnchor = false);
	/// Переместить все курсоры в конец их строк.
	bool moveCursorsToLineEnd(bool keepAnchor = false);
	/// Переместить все курсоры в конкретную позицию (она одна на весь набор).
	bool moveCursorsTo(int line, int column, bool keepAnchor = false);
	/// Сместить все курсоры относительно текущего места: строка — на
	/// lineDelta в границах буфера, затем колонка — на columnDelta в
	/// пределах полученной строки.
	bool moveCursorsBy(int lineDelta, int columnDelta, bool keepAnchor = false);
	/// Выделить весь буфер одним курсором от начала к концу.
	bool selectAll();

	// ------------------------------------------------------- чтение выделения
	bool hasSelection() const;
	/// Суммарный размер выделений в символах (переводы строк считаются).
	int selectionSize() const;
	/// Текст выделений в текстовом порядке; при нескольких курсорах
	/// фрагменты разделены '\n'. Без выделения — пустая строка.
	QString selectionText() const;
	/// Выделение построчно — то, что нужно для нативной передачи QStringList.
	QStringList selectionLines() const;
	/// Тексты выделений по курсорам (порядок курсоров; без выделения — пусто).
	QVector<QString> selectionTexts() const;
	/// Положить выделение в другой буфер (с заменой его содержимого).
	bool copySelectionTo(ContextBuffer& target) const;

	// ------------------------------------------------------- правка по курсорам
	/// Вставить текст во всех курсорах: выделение заменяется, без выделения
	/// текст вставляется в каретку.
	bool insertText(const QString& text);
	/// Явная замена выделения/данных; синоним insertText().
	bool replaceSelection(const QString& text);
	/// Удалить выделения всех курсоров. Без выделений возвращает false.
	bool deleteSelection();
	/// Удаление «как клавишей»: выделение, иначе один символ вперёд
	/// (backwards = true — назад, включая перевод строки).
	bool deleteAtCursors(bool backwards = false);

	// ------------------------------------------------------------------ копия
	/// Полная независимая копия: данные, mime-типы и набор курсоров.
	/// Изменения копии не влияют на исходный буфер.
	std::shared_ptr<ContextBuffer> clone() const;

	/// Заменить содержимое копией другого буфера, сохранив саму сущность:
	/// наблюдатели, права доступа и ссылки владельцев остаются прежними.
	/// После копирования данные независимы от источника. Используется, когда
	/// копируют в уже существующее имя: редакторы, подключённые к буферу,
	/// не теряют связь с ним.
	bool assignFrom(const ContextBuffer& other);

	// --------------------------------------------------------- память, подкачка
	void setMemoryBudget(qint64 bytes);
	qint64 memoryBudget() const;
	qint64 bufferedBytes() const;
	int spilledPageCount() const;
	QString spillFilePath() const;

	/// Подменить хранилище выгруженных страниц модели.
	///
	/// Буфер, подключённый к кешу базы данных, сохраняет изменённые страницы
	/// (и, значит, несохранённое содержимое) между перезапусками приложения.
	/// Пустой указатель возвращает временный файл. Хранилище принадлежит
	/// вызывающей стороне: `clear()`/`reset()` модели его не сбрасывают.
	void setSpillStore(std::shared_ptr<IPagedSpillStore> store);

private:
	struct Private;
	std::unique_ptr<Private> d;
};
