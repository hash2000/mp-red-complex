#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/DataStream/paged_text/i_paged_spill_store.h"
#include "Libs/DataStream/paged_text/paged_document_buffer.h"
#include "Libs/DataStream/paged_text/paged_file_indexer.h"

#include <QSet>
#include <QStringConverter>
#include <QtGlobal>

#include <algorithm>

namespace {
/// Mime-тип текстового содержимого по умолчанию.
const QString kTextPlainMime = QStringLiteral("text/plain");
}

ContextBufferCursor ContextBufferCursor::caret(int line, int column) {
	ContextBufferCursor cursor;
	cursor.line = line;
	cursor.column = column;
	cursor.anchorLine = line;
	cursor.anchorColumn = column;
	return cursor;
}

ContextBufferCursor ContextBufferCursor::selection(int anchorLine, int anchorColumn,
	int line, int column) {
	ContextBufferCursor cursor;
	cursor.line = line;
	cursor.column = column;
	cursor.anchorLine = anchorLine;
	cursor.anchorColumn = anchorColumn;
	return cursor;
}

bool ContextBufferCursor::hasSelection() const {
	return line != anchorLine || column != anchorColumn;
}

void ContextBufferCursor::normalized(int& startLine, int& startColumn,
	int& endLine, int& endColumn) const {
	if (line < anchorLine
		|| (line == anchorLine && column < anchorColumn)) {
		startLine = line;
		startColumn = column;
		endLine = anchorLine;
		endColumn = anchorColumn;
		return;
	}

	startLine = anchorLine;
	startColumn = anchorColumn;
	endLine = line;
	endColumn = column;
}

bool ContextBufferCursor::operator==(const ContextBufferCursor& other) const {
	return line == other.line && column == other.column
		&& anchorLine == other.anchorLine && anchorColumn == other.anchorColumn;
}

bool ContextBufferCursor::operator!=(const ContextBufferCursor& other) const {
	return !(*this == other);
}

class ContextBuffer::Private {
public:
	Private() {
		document = std::make_shared<PagedDocumentBuffer>();
		document->resetEmpty(QByteArray("UTF-8"));
		cursors.append(ContextBufferCursor::caret(0, 0));
	}

	/// Диапазон правки: координаты — логическая строка и колонка в символах.
	struct EditRange {
		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		QString text;
	};

	std::shared_ptr<PagedDocumentBuffer> document;
	QStringList mimeTypes { kTextPlainMime };
	QVector<ContextBufferCursor> cursors;

	/// Владелец эксклюзивного доступа писателя; nullptr — доступ свободен.
	const void* writer = nullptr;
	QVector<IPagedTextBufferObserver*> observers;
	quint64 revision = 0;

	void notifyAccessChanged() {
		const QVector<IPagedTextBufferObserver*> current = observers;
		for (IPagedTextBufferObserver* observer : current) {
			if (observers.contains(observer)) {
				observer->pagedTextBufferAccessChanged();
			}
		}
	}

	void notifyChanged() {
		// Внешняя правка (например, копирование в буфер) могла сократить
		// документ: курсоры не должны выходить за его границы.
		sanitizeCursors();
		revision++;
		const QVector<IPagedTextBufferObserver*> current = observers;
		for (IPagedTextBufferObserver* observer : current) {
			if (observers.contains(observer)) {
				observer->pagedTextBufferChanged();
			}
		}
	}

	int lineCount() const {
		return document ? document->lineCount() : 0;
	}

	int lineLength(int line) const {
		return document ? document->lineAt(line).size() : 0;
	}

	ContextBufferCursor sanitizeCursor(ContextBufferCursor cursor) const {
		const int total = lineCount();
		if (total <= 0) {
			return ContextBufferCursor::caret(0, 0);
		}

		cursor.line = qBound(0, cursor.line, total - 1);
		cursor.column = qBound(0, cursor.column, lineLength(cursor.line));
		cursor.anchorLine = qBound(0, cursor.anchorLine, total - 1);
		cursor.anchorColumn = qBound(0, cursor.anchorColumn, lineLength(cursor.anchorLine));
		return cursor;
	}

	/// Приводит набор к правилам буфера: координаты в границах, не больше
	/// одного курсора на строку (остаётся последний), курсор есть всегда.
	void sanitizeCursors() {
		QVector<ContextBufferCursor> result;
		result.reserve(cursors.size());
		QSet<int> usedLines;
		for (int i = cursors.size() - 1; i >= 0; i--) {
			const ContextBufferCursor cursor = sanitizeCursor(cursors.at(i));
			if (usedLines.contains(cursor.line)) {
				continue;
			}
			usedLines.insert(cursor.line);
			result.prepend(cursor);
		}

		if (result.isEmpty()) {
			result.append(ContextBufferCursor::caret(0, 0));
		}

		cursors = result;
	}

	/// Курсоры в текстовом порядке: по началу нормализованного выделения.
	QVector<int> textOrderedCursorIndexes() const {
		QVector<int> indexes;
		indexes.reserve(cursors.size());
		for (int i = 0; i < cursors.size(); i++) {
			indexes.append(i);
		}

		std::stable_sort(indexes.begin(), indexes.end(), [this](int left, int right) {
			int leftStartLine = 0;
			int leftStartColumn = 0;
			int leftEndLine = 0;
			int leftEndColumn = 0;
			cursors.at(left).normalized(leftStartLine, leftStartColumn,
				leftEndLine, leftEndColumn);
			int rightStartLine = 0;
			int rightStartColumn = 0;
			int rightEndLine = 0;
			int rightEndColumn = 0;
			cursors.at(right).normalized(rightStartLine, rightStartColumn,
				rightEndLine, rightEndColumn);
			if (leftStartLine != rightStartLine) {
				return leftStartLine < rightStartLine;
			}
			return leftStartColumn < rightStartColumn;
		});
		return indexes;
	}

	QString selectionTextFor(const ContextBufferCursor& cursor) const {
		if (!cursor.hasSelection()) {
			return QString();
		}

		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		cursor.normalized(startLine, startColumn, endLine, endColumn);
		const int total = lineCount();
		startLine = qBound(0, startLine, qMax(0, total - 1));
		endLine = qBound(startLine, endLine, qMax(0, total - 1));
		startColumn = qBound(0, startColumn, lineLength(startLine));
		endColumn = qBound(0, endColumn, lineLength(endLine));

		QString result;
		for (int line = startLine; line <= endLine; line++) {
			const QString text = document->lineAt(line);
			const int from = line == startLine ? startColumn : 0;
			const int to = line == endLine ? endColumn : text.size();
			result.append(text.mid(from, qMax(0, to - from)));
			if (line < endLine) {
				result.append(QLatin1Char('\n'));
			}
		}
		return result;
	}

	int selectionSizeFor(const ContextBufferCursor& cursor) const {
		if (!cursor.hasSelection()) {
			return 0;
		}

		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		cursor.normalized(startLine, startColumn, endLine, endColumn);
		const int total = lineCount();
		startLine = qBound(0, startLine, qMax(0, total - 1));
		endLine = qBound(startLine, endLine, qMax(0, total - 1));
		startColumn = qBound(0, startColumn, lineLength(startLine));
		endColumn = qBound(0, endColumn, lineLength(endLine));

		int size = 0;
		for (int line = startLine; line <= endLine; line++) {
			const int length = lineLength(line);
			const int from = line == startLine ? startColumn : 0;
			const int to = line == endLine ? endColumn : length;
			size += qMax(0, to - from);
			if (line < endLine) {
				size++; // перевод строки между строками выделения
			}
		}
		return size;
	}

	void mapCaretAfterEdit(const QVector<EditRange>& edits, int index,
		int& line, int& column) const {
		const EditRange& edit = edits.at(index);

		int deltaAbove = 0;
		for (int i = 0; i < edits.size(); i++) {
			if (i == index) {
				continue;
			}

			const EditRange& other = edits.at(i);
			const bool above = other.startLine < edit.startLine
				|| (other.startLine == edit.startLine
					&& other.startColumn < edit.startColumn);
			if (!above) {
				continue;
			}

			deltaAbove += other.text.count(QLatin1Char('\n'))
				- (other.endLine - other.startLine);
		}

		if (edit.text.isEmpty()) {
			line = edit.startLine + deltaAbove;
			column = edit.startColumn;
			return;
		}

		const QStringList parts = edit.text.split(QLatin1Char('\n'));
		line = edit.startLine + deltaAbove + parts.size() - 1;
		column = parts.size() == 1
			? edit.startColumn + edit.text.size()
			: parts.last().size();
	}

	/// Применяет правки ко всем курсорам: снизу вверх, с объединением
	/// пересекающихся удалений; курсоры встают в концы вставленного текста
	/// (или в начало удаления).
	bool applyEdits(const QVector<EditRange>& sourceEdits) {
		if (!document || sourceEdits.isEmpty()) {
			return false;
		}

		QVector<EditRange> edits;
		edits.reserve(sourceEdits.size());
		for (const EditRange& edit : sourceEdits) {
			if (edit.startLine == edit.endLine && edit.startColumn == edit.endColumn
				&& edit.text.isEmpty()) {
				continue;
			}
			edits.append(edit);
		}
		if (edits.isEmpty()) {
			return false;
		}

		const auto lessPosition = [](int leftLine, int leftColumn,
			int rightLine, int rightColumn) {
			return leftLine < rightLine
				|| (leftLine == rightLine && leftColumn < rightColumn);
		};

		// Пересекающиеся диапазоны: удаления объединяются, вставки
		// отбрасываются, чтобы один текст не удалился и не вставился дважды.
		std::sort(edits.begin(), edits.end(), [](const EditRange& left,
			const EditRange& right) {
			if (left.startLine != right.startLine) {
				return left.startLine < right.startLine;
			}
			return left.startColumn < right.startColumn;
		});

		QVector<EditRange> accepted;
		for (const EditRange& edit : edits) {
			if (accepted.isEmpty()) {
				accepted.append(edit);
				continue;
			}

			EditRange& last = accepted.last();
			const bool overlaps = !lessPosition(last.endLine, last.endColumn,
				edit.startLine, edit.startColumn);
			if (!overlaps) {
				accepted.append(edit);
				continue;
			}

			if (edit.text.isEmpty() && last.text.isEmpty()) {
				if (lessPosition(last.endLine, last.endColumn,
					edit.endLine, edit.endColumn)) {
					last.endLine = edit.endLine;
					last.endColumn = edit.endColumn;
				}
			}
		}

		QVector<ContextBufferCursor> carets;
		carets.reserve(accepted.size());
		for (int i = 0; i < accepted.size(); i++) {
			int line = 0;
			int column = 0;
			mapCaretAfterEdit(accepted, i, line, column);
			carets.append(ContextBufferCursor::caret(line, column));
		}

		// Правки применяются снизу вверх: координаты верхних от нижних
		// не зависят.
		for (int i = accepted.size() - 1; i >= 0; i--) {
			const EditRange& edit = accepted.at(i);
			document->replace(edit.startLine, edit.startColumn,
				edit.endLine, edit.endColumn, edit.text);
		}

		cursors = carets;
		sanitizeCursors();
		notifyChanged();
		return true;
	}

	/// Диапазон правки для курсора: выделение либо каретка.
	EditRange editForCursor(const ContextBufferCursor& cursor,
		const QString& text) const {
		EditRange edit;
		edit.text = text;
		if (cursor.hasSelection()) {
			cursor.normalized(edit.startLine, edit.startColumn,
				edit.endLine, edit.endColumn);
		}
		else {
			edit.startLine = cursor.line;
			edit.startColumn = cursor.column;
			edit.endLine = cursor.line;
			edit.endColumn = cursor.column;
		}
		return edit;
	}

	bool anySelection() const {
		for (const ContextBufferCursor& cursor : cursors) {
			if (cursor.hasSelection()) {
				return true;
			}
		}
		return false;
	}
};

ContextBuffer::ContextBuffer() : d(std::make_unique<Private>()) {
}

ContextBuffer::ContextBuffer(const QString& text) : ContextBuffer() {
	setText(text);
}

ContextBuffer::~ContextBuffer() = default;

QStringList ContextBuffer::mimeTypes() const {
	return d->mimeTypes;
}

void ContextBuffer::setMimeTypes(const QStringList& mimeTypes) {
	QStringList normalized;
	for (const QString& raw : mimeTypes) {
		const QString mime = raw.trimmed();
		if (mime.isEmpty() || normalized.contains(mime, Qt::CaseInsensitive)) {
			continue;
		}
		normalized.append(mime);
	}

	d->mimeTypes = normalized;
}

bool ContextBuffer::hasMimeType(const QString& mimeType) const {
	return d->mimeTypes.contains(mimeType, Qt::CaseInsensitive);
}

QString ContextBuffer::mimeTypeString() const {
	return d->mimeTypes.join(QStringLiteral(", "));
}

bool ContextBuffer::isEmpty() const {
	return d->lineCount() <= 1 && d->lineLength(0) == 0;
}

int ContextBuffer::lineCount() const {
	return d->lineCount();
}

int ContextBuffer::maxLineLength() const {
	return d->document ? d->document->maxLineLength() : 0;
}

int ContextBuffer::characterCount() const {
	const int total = d->lineCount();
	if (total <= 0) {
		return 0;
	}

	int count = total - 1; // переводы строк между строками
	for (int line = 0; line < total; line++) {
		count += d->lineLength(line);
	}
	return count;
}

QString ContextBuffer::lineAt(int line) const {
	return d->document ? d->document->lineAt(line) : QString();
}

QStringList ContextBuffer::lines(int fromLine, int count) const {
	const int total = d->lineCount();
	if (total <= 0) {
		return { };
	}

	const int from = qBound(0, fromLine, total - 1);
	const int last = count < 0 ? total : qMin(total, from + count);
	QStringList result;
	result.reserve(qMax(0, last - from));
	for (int line = from; line < last; line++) {
		result.append(d->document->lineAt(line));
	}
	return result;
}

QString ContextBuffer::text() const {
	const int total = d->lineCount();
	if (total <= 0) {
		return QString();
	}

	QString result;
	for (int line = 0; line < total; line++) {
		if (line > 0) {
			result.append(QLatin1Char('\n'));
		}
		result.append(d->document->lineAt(line));
	}
	return result;
}

bool ContextBuffer::setText(const QString& text) {
	if (!d->document) {
		return false;
	}

	const int total = d->lineCount();
	if (total <= 0) {
		d->document->resetEmpty(QByteArray("UTF-8"));
	}
	else {
		const int last = total - 1;
		d->document->replace(0, 0, last, d->lineLength(last), text);
	}

	d->cursors = { ContextBufferCursor::caret(0, 0) };
	d->notifyChanged();
	return true;
}

bool ContextBuffer::replaceRange(int startLine, int startColumn, int endLine,
	int endColumn, const QString& text) {
	if (!d->document) {
		return false;
	}

	const bool replaced = d->document->replace(startLine, startColumn,
		endLine, endColumn, text);
	d->sanitizeCursors();
	if (replaced) {
		d->notifyChanged();
	}
	return replaced;
}

bool ContextBuffer::clear() {
	return setText(QString());
}

QString ContextBuffer::path() const {
	return d->document ? d->document->path() : QString();
}

bool ContextBuffer::hasFile() const {
	return d->document && d->document->hasFile();
}

QString ContextBuffer::encoding() const {
	return d->document
		? QString::fromLatin1(d->document->encodingName())
		: QStringLiteral("UTF-8");
}

bool ContextBuffer::hasChanges() const {
	return d->document && d->document->hasChanges();
}

int ContextBuffer::changedPageCount() const {
	return d->document ? d->document->dirtyPageCount() : 0;
}

bool ContextBuffer::loadFile(const QString& path, const QString& encoding,
	QString* error) {
	if (error) {
		error->clear();
	}
	if (!d->document) {
		return false;
	}
	if (path.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не задан путь к файлу буфера");
		}
		return false;
	}

	const QByteArray codecName = encoding.isEmpty()
		? QByteArray("UTF-8") : encoding.toLatin1();
	if (!QStringConverter::encodingForName(codecName).has_value()) {
		if (error) {
			*error = QStringLiteral("Неизвестная кодировка: %1").arg(encoding);
		}
		return false;
	}

	const PagedIndexResult indexed = indexPagedFile(path, nullptr);
	if (!indexed.ok || indexed.cancelled) {
		if (error) {
			*error = indexed.error.isEmpty()
				? QStringLiteral("Не удалось проиндексировать файл: %1").arg(path)
				: indexed.error;
		}
		return false;
	}

	d->document->reset(path, codecName, indexed.lineStarts,
		indexed.fileSize, indexed.maxLineLength);
	d->cursors = { ContextBufferCursor::caret(0, 0) };
	d->notifyChanged();
	return true;
}

PagedDocumentBuffer* ContextBuffer::document() {
	return d->document.get();
}

const PagedDocumentBuffer* ContextBuffer::document() const {
	return d->document.get();
}

qint64 ContextBuffer::fileSize() const {
	return d->document ? d->document->sourceFileSize() : 0;
}

quint64 ContextBuffer::revision() const {
	return d->revision;
}

void ContextBuffer::notifyChanged() {
	d->notifyChanged();
}

bool ContextBuffer::requestWriteAccess(const void* owner) {
	if (!owner) {
		return false;
	}

	if (d->writer == owner) {
		return true;
	}

	if (d->writer) {
		return false;
	}

	d->writer = owner;
	d->notifyAccessChanged();
	return true;
}

bool ContextBuffer::releaseWriteAccess(const void* owner) {
	if (!owner || d->writer != owner) {
		return false;
	}

	d->writer = nullptr;
	d->notifyAccessChanged();
	return true;
}

bool ContextBuffer::hasWriteAccess(const void* owner) const {
	return owner && d->writer == owner;
}

bool ContextBuffer::isWriteAccessFree() const {
	return d->writer == nullptr;
}

const void* ContextBuffer::writeAccessOwner() const {
	return d->writer;
}

void ContextBuffer::addObserver(IPagedTextBufferObserver* observer) {
	if (!observer || d->observers.contains(observer)) {
		return;
	}

	d->observers.append(observer);
}

void ContextBuffer::removeObserver(IPagedTextBufferObserver* observer) {
	d->observers.removeAll(observer);
}

bool ContextBuffer::saveTo(const QString& path, QString* error,
	const std::function<QString(const QString&)>& lineTransform) {
	if (error) {
		error->clear();
	}
	if (!d->document) {
		return false;
	}
	if (path.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не задан путь для сохранения буфера");
		}
		return false;
	}

	// Кодировку и перевод строки берём у модели: она помнит исходный файл.
	const QByteArray codecName = d->document->encodingName();
	if (!d->document->saveTo(path, error, lineTransform)) {
		return false;
	}

	// После записи переиндексируем файл в той же модели: изменённые
	// страницы становятся чистыми, а path() — путь записанного файла.
	const PagedIndexResult indexed = indexPagedFile(path, nullptr);
	if (!indexed.ok || indexed.cancelled) {
		if (error) {
			*error = indexed.error.isEmpty()
				? QStringLiteral("Файл записан, но не удалось перечитать его: %1")
					.arg(path)
				: indexed.error;
		}
		return false;
	}

	d->document->reset(path, codecName, indexed.lineStarts,
		indexed.fileSize, indexed.maxLineLength);
	d->cursors = { ContextBufferCursor::caret(0, 0) };
	d->notifyChanged();
	return true;
}

bool ContextBuffer::saveFile(const QString& path, QString* error) {
	return saveTo(path, error, { });
}

int ContextBuffer::cursorCount() const {
	return d->cursors.size();
}

QVector<ContextBufferCursor> ContextBuffer::cursors() const {
	return d->cursors;
}

bool ContextBuffer::setCursors(const QVector<ContextBufferCursor>& cursors) {
	d->cursors = cursors;
	d->sanitizeCursors();
	return true;
}

bool ContextBuffer::addCursor(int line, int column, int anchorLine,
	int anchorColumn) {
	ContextBufferCursor cursor;
	if (anchorLine < 0) {
		cursor = ContextBufferCursor::caret(line, column);
	}
	else {
		cursor = ContextBufferCursor::selection(anchorLine,
			qMax(0, anchorColumn), line, column);
	}
	cursor = d->sanitizeCursor(cursor);

	for (ContextBufferCursor& existing : d->cursors) {
		if (existing.line == cursor.line) {
			existing = cursor;
			d->sanitizeCursors();
			return true;
		}
	}

	d->cursors.append(cursor);
	d->sanitizeCursors();
	return true;
}

bool ContextBuffer::removeCursorAtLine(int line) {
	for (int i = 0; i < d->cursors.size(); i++) {
		if (d->cursors.at(i).line != line) {
			continue;
		}

		d->cursors.removeAt(i);
		d->sanitizeCursors();
		return true;
	}
	return false;
}

bool ContextBuffer::clearCursors() {
	d->cursors = { ContextBufferCursor::caret(0, 0) };
	return true;
}

bool ContextBuffer::moveCursorsToLineStart(bool keepAnchor) {
	const auto apply = [this, keepAnchor](const ContextBufferCursor& cursor) {
		ContextBufferCursor result = cursor;
		result.column = 0;
		if (!keepAnchor) {
			result.anchorLine = result.line;
			result.anchorColumn = 0;
		}
		else if (!cursor.hasSelection()) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		return result;
	};

	QVector<ContextBufferCursor> moved;
	moved.reserve(d->cursors.size());
	for (const ContextBufferCursor& cursor : d->cursors) {
		moved.append(apply(cursor));
	}
	d->cursors = moved;
	d->sanitizeCursors();
	return true;
}

bool ContextBuffer::moveCursorsToLineEnd(bool keepAnchor) {
	const auto apply = [this, keepAnchor](const ContextBufferCursor& cursor) {
		ContextBufferCursor result = cursor;
		result.column = d->lineLength(cursor.line);
		if (!keepAnchor) {
			result.anchorLine = result.line;
			result.anchorColumn = result.column;
		}
		else if (!cursor.hasSelection()) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		return result;
	};

	QVector<ContextBufferCursor> moved;
	moved.reserve(d->cursors.size());
	for (const ContextBufferCursor& cursor : d->cursors) {
		moved.append(apply(cursor));
	}
	d->cursors = moved;
	d->sanitizeCursors();
	return true;
}

bool ContextBuffer::moveCursorsTo(int line, int column, bool keepAnchor) {
	const ContextBufferCursor target = d->sanitizeCursor(
		ContextBufferCursor::caret(line, column));

	QVector<ContextBufferCursor> moved;
	moved.reserve(d->cursors.size());
	for (const ContextBufferCursor& cursor : d->cursors) {
		ContextBufferCursor result = cursor;
		result.line = target.line;
		result.column = target.column;
		if (!keepAnchor) {
			result.anchorLine = target.line;
			result.anchorColumn = target.column;
		}
		else if (!cursor.hasSelection()) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		moved.append(result);
	}
	d->cursors = moved;
	d->sanitizeCursors();
	return true;
}

bool ContextBuffer::moveCursorsBy(int lineDelta, int columnDelta, bool keepAnchor) {
	const int total = d->lineCount();
	if (total <= 0) {
		return false;
	}

	QVector<ContextBufferCursor> moved;
	moved.reserve(d->cursors.size());
	for (const ContextBufferCursor& cursor : d->cursors) {
		ContextBufferCursor result = cursor;
		result.line = qBound(0, cursor.line + lineDelta, total - 1);
		result.column = qBound(0, cursor.column + columnDelta,
			d->lineLength(result.line));
		if (!keepAnchor) {
			result.anchorLine = result.line;
			result.anchorColumn = result.column;
		}
		else if (!cursor.hasSelection()) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		moved.append(result);
	}
	d->cursors = moved;
	d->sanitizeCursors();
	return true;
}

bool ContextBuffer::selectAll() {
	const int total = d->lineCount();
	if (total <= 0) {
		return false;
	}

	const int lastLine = total - 1;
	d->cursors = { ContextBufferCursor::selection(0, 0,
		lastLine, d->lineLength(lastLine)) };
	return true;
}

bool ContextBuffer::hasSelection() const {
	return d->anySelection();
}

int ContextBuffer::selectionSize() const {
	int size = 0;
	for (const ContextBufferCursor& cursor : d->cursors) {
		size += d->selectionSizeFor(cursor);
	}
	return size;
}

QString ContextBuffer::selectionText() const {
	QVector<QString> texts;
	texts.reserve(d->cursors.size());
	for (const int index : d->textOrderedCursorIndexes()) {
		const ContextBufferCursor& cursor = d->cursors.at(index);
		if (!cursor.hasSelection()) {
			continue;
		}
		texts.append(d->selectionTextFor(cursor));
	}
	if (texts.isEmpty()) {
		return QString();
	}

	return texts.join(QLatin1Char('\n'));
}

QStringList ContextBuffer::selectionLines() const {
	if (!hasSelection()) {
		return { };
	}

	return selectionText().split(QLatin1Char('\n'));
}

QVector<QString> ContextBuffer::selectionTexts() const {
	QVector<QString> result;
	result.reserve(d->cursors.size());
	for (const ContextBufferCursor& cursor : d->cursors) {
		result.append(d->selectionTextFor(cursor));
	}
	return result;
}

bool ContextBuffer::copySelectionTo(ContextBuffer& target) const {
	if (!hasSelection()) {
		return false;
	}

	return target.setText(selectionText());
}

bool ContextBuffer::insertText(const QString& text) {
	if (!text.isEmpty()) {
		QVector<Private::EditRange> edits;
		edits.reserve(d->cursors.size());
		for (const ContextBufferCursor& cursor : d->cursors) {
			edits.append(d->editForCursor(cursor, text));
		}
		return d->applyEdits(edits);
	}

	// Пустой текст — это удаление выделения, если оно есть.
	return deleteSelection();
}

bool ContextBuffer::replaceSelection(const QString& text) {
	return insertText(text);
}

bool ContextBuffer::deleteSelection() {
	QVector<Private::EditRange> edits;
	edits.reserve(d->cursors.size());
	for (const ContextBufferCursor& cursor : d->cursors) {
		if (!cursor.hasSelection()) {
			continue;
		}
		edits.append(d->editForCursor(cursor, QString()));
	}
	return d->applyEdits(edits);
}

bool ContextBuffer::deleteAtCursors(bool backwards) {
	const int total = d->lineCount();
	if (total <= 0) {
		return false;
	}

	QVector<Private::EditRange> edits;
	edits.reserve(d->cursors.size());
	for (const ContextBufferCursor& cursor : d->cursors) {
		if (cursor.hasSelection()) {
			edits.append(d->editForCursor(cursor, QString()));
			continue;
		}

		Private::EditRange edit;
		if (!backwards) {
			if (cursor.column < d->lineLength(cursor.line)) {
				edit.startLine = cursor.line;
				edit.startColumn = cursor.column;
				edit.endLine = cursor.line;
				edit.endColumn = cursor.column + 1;
			}
			else if (cursor.line + 1 < total) {
				edit.startLine = cursor.line;
				edit.startColumn = cursor.column;
				edit.endLine = cursor.line + 1;
				edit.endColumn = 0;
			}
			else {
				continue;
			}
		}
		else if (cursor.column > 0) {
			edit.startLine = cursor.line;
			edit.startColumn = cursor.column - 1;
			edit.endLine = cursor.line;
			edit.endColumn = cursor.column;
		}
		else if (cursor.line > 0) {
			edit.startLine = cursor.line - 1;
			edit.startColumn = d->lineLength(cursor.line - 1);
			edit.endLine = cursor.line;
			edit.endColumn = 0;
		}
		else {
			continue;
		}

		edits.append(edit);
	}

	return d->applyEdits(edits);
}

std::shared_ptr<ContextBuffer> ContextBuffer::clone() const {
	auto copy = std::make_shared<ContextBuffer>();
	copy->d->document = d->document ? d->document->clone()
		: std::make_shared<PagedDocumentBuffer>();
	copy->d->mimeTypes = d->mimeTypes;
	copy->d->cursors = d->cursors;
	return copy;
}

bool ContextBuffer::assignFrom(const ContextBuffer& other) {
	if (this == &other) {
		return true;
	}
	if (!other.d->document) {
		return false;
	}

	// Данные заменяются целиком, но writer и наблюдатели этого буфера
	// остаются: именно они держат связь редакторов с общей сущностью.
	// Модель копируется в существующий объект, поэтому указатель, который
	// держит подключённый редактор, остаётся действительным.
	if (!d->document) {
		d->document = std::make_shared<PagedDocumentBuffer>();
	}
	*d->document = *other.d->document;
	d->mimeTypes = other.d->mimeTypes;
	d->cursors = other.d->cursors;
	d->sanitizeCursors();
	d->notifyChanged();
	return true;
}

void ContextBuffer::setMemoryBudget(qint64 bytes) {
	if (d->document) {
		d->document->setMemoryBudget(bytes);
	}
}

qint64 ContextBuffer::memoryBudget() const {
	return d->document ? d->document->memoryBudget() : 0;
}

qint64 ContextBuffer::bufferedBytes() const {
	return d->document ? d->document->bufferedBytes() : 0;
}

int ContextBuffer::spilledPageCount() const {
	return d->document ? d->document->spilledPageCount() : 0;
}

QString ContextBuffer::spillFilePath() const {
	return d->document ? d->document->spillFilePath() : QString();
}

void ContextBuffer::setSpillStore(std::shared_ptr<IPagedSpillStore> store) {
	if (d->document) {
		d->document->setSpillStore(std::move(store));
	}
}
