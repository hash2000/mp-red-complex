#include "Libs/DataStream/paged_text/paged_edit_history.h"
#include "Libs/DataStream/paged_text/paged_state_io.h"

#include <QDataStream>
#include <QIODevice>

namespace {

/// Предел числа снимков в одной записи истории при чтении: защита от
/// порченого состояния. Правка затрагивает страницы, а не миллионы записей.
constexpr qint32 kMaxRecordEntries = 1000 * 1000;

bool failHistory(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
	return false;
}

void writeStack(QDataStream& out, const QList<PagedEditRecord>& stack) {
	out << static_cast<qint32>(stack.size());
	for (const PagedEditRecord& record : stack) {
		out << static_cast<qint32>(record.before.size());
		for (const auto& entry : record.before) {
			paged_state::writePageEntry(out, entry);
		}
		out << static_cast<qint32>(record.after.size());
		for (const auto& entry : record.after) {
			paged_state::writePageEntry(out, entry);
		}
		paged_state::writeCursor(out, record.cursorBefore);
		paged_state::writeCursor(out, record.cursorAfter);
		paged_state::writeCursors(out, record.extraCursorsBefore);
		paged_state::writeCursors(out, record.extraCursorsAfter);
		out << static_cast<qint32>(record.mergeKind)
			<< record.stamp << record.cost;
	}
}

bool readStack(QDataStream& in, QList<PagedEditRecord>& stack, QString* error) {
	stack.clear();

	qint32 count = 0;
	in >> count;
	if (in.status() != QDataStream::Ok || count < 0
		|| count > PagedEditHistory::kMaxRecords) {
		return failHistory(error, QStringLiteral(
			"Недопустимое число записей истории: %1").arg(count));
	}

	for (qint32 i = 0; i < count; i++) {
		PagedEditRecord record;

		qint32 beforeCount = 0;
		in >> beforeCount;
		if (in.status() != QDataStream::Ok || beforeCount < 0
			|| beforeCount > kMaxRecordEntries) {
			return failHistory(error, QStringLiteral(
				"Недопустимое число снимков «до» в записи %1: %2")
				.arg(i).arg(beforeCount));
		}
		record.before.reserve(beforeCount);
		for (qint32 entry = 0; entry < beforeCount; entry++) {
			QPair<int, PagedPageSnapshot> item;
			if (!paged_state::readPageEntry(in, item, error)) {
				return false;
			}
			record.before.append(item);
		}

		qint32 afterCount = 0;
		in >> afterCount;
		if (in.status() != QDataStream::Ok || afterCount < 0
			|| afterCount > kMaxRecordEntries) {
			return failHistory(error, QStringLiteral(
				"Недопустимое число снимков «после» в записи %1: %2")
				.arg(i).arg(afterCount));
		}
		record.after.reserve(afterCount);
		for (qint32 entry = 0; entry < afterCount; entry++) {
			QPair<int, PagedPageSnapshot> item;
			if (!paged_state::readPageEntry(in, item, error)) {
				return false;
			}
			record.after.append(item);
		}

		if (!paged_state::readCursor(in, record.cursorBefore, error)
			|| !paged_state::readCursor(in, record.cursorAfter, error)
			|| !paged_state::readCursors(in, record.extraCursorsBefore, error)
			|| !paged_state::readCursors(in, record.extraCursorsAfter, error)) {
			return false;
		}

		qint32 mergeKind = 0;
		in >> mergeKind >> record.stamp >> record.cost;
		if (in.status() != QDataStream::Ok) {
			return failHistory(error, QStringLiteral(
				"Состояние истории обрывается на записи %1").arg(i));
		}
		if (mergeKind < 0) {
			return failHistory(error, QStringLiteral(
				"Недопустимый вид склейки в записи %1: %2").arg(i).arg(mergeKind));
		}

		record.mergeKind = mergeKind;
		if (record.cost < 0) {
			record.cost = 0;
		}
		stack.append(record);
	}

	return true;
}

} // namespace

void PagedEditHistory::clear() {
	undoStack.clear();
	redoStack.clear();
	totalCost = 0;
}

qint64 PagedEditHistory::costOf(const PagedEditRecord& record) {
	// Оценка объёма снимков: массив указателей на строки плюс сами строки.
	// Данные строк разделяются между снимками (QString — copy-on-write,
	// а правка всегда создаёт новую строку целиком), поэтому оценка сверху.
	const auto snapshotCost = [](const PagedPageSnapshot& snapshot) {
		qint64 cost = snapshot.lines.size() * static_cast<qint64>(sizeof(QString));
		for (const QString& line : snapshot.lines) {
			cost += line.size() * 2;
		}
		return cost;
	};

	qint64 cost = 0;
	for (const auto& entry : record.before) {
		cost += snapshotCost(entry.second);
	}
	for (const auto& entry : record.after) {
		cost += snapshotCost(entry.second);
	}
	return cost;
}

void PagedEditHistory::materializeSnapshots(
	const std::function<PagedPageSnapshot(int page, const PagedPageSnapshot&)>& fix) {
	if (!fix) {
		return;
	}

	// Снимок чистый — значит, «читать из файла». После записи файла такое
	// чтение вернуло бы уже сохранённое содержимое, поэтому текст нужно
	// получить до записи и хранить явно.
	const auto materializeStack = [&fix](QList<PagedEditRecord>& stack) {
		for (PagedEditRecord& record : stack) {
			auto apply = [&fix](QVector<QPair<int, PagedPageSnapshot>>& entries) {
				for (auto& entry : entries) {
					if (entry.second.dirty) {
						continue;
					}
					entry.second = fix(entry.first, entry.second);
				}
			};
			apply(record.before);
			apply(record.after);
			record.cost = costOf(record);
		}
	};

	materializeStack(undoStack);
	materializeStack(redoStack);
	totalCost = 0;
	for (const PagedEditRecord& record : undoStack) {
		totalCost += record.cost;
	}
	for (const PagedEditRecord& record : redoStack) {
		totalCost += record.cost;
	}
	trim();
}

void PagedEditHistory::markCurrentClean() {
	// История линейна: стек повтора после правок пуст, а верхняя запись
	// стека отмены заканчивается текущим содержимым. После успешной записи
	// оно снова совпадает с файлом, поэтому снимки «после» можно вернуть
	// к дешёвому виду «читать из файла» и не держать текст в памяти.
	if (undoStack.isEmpty() || !redoStack.isEmpty()) {
		return;
	}

	PagedEditRecord& top = undoStack.last();
	for (auto& entry : top.after) {
		entry.second = PagedPageSnapshot();
	}
	totalCost -= top.cost;
	top.cost = costOf(top);
	totalCost += top.cost;
}

bool PagedEditHistory::samePages(const PagedEditRecord& left,
	const PagedEditRecord& right) {
	if (left.before.size() != right.before.size()) {
		return false;
	}
	for (int i = 0; i < left.before.size(); i++) {
		if (left.before.at(i).first != right.before.at(i).first) {
			return false;
		}
	}
	return true;
}

bool PagedEditHistory::samePosition(const PagedCursorState& left,
	const PagedCursorState& right) {
	return left.line == right.line && left.column == right.column;
}

bool PagedEditHistory::push(PagedEditRecord record, bool allowMerge) {
	if (record.before.isEmpty()) {
		return false;
	}

	// Новая правка обнуляет повтор: ветка истории стала другой.
	for (const PagedEditRecord& dropped : redoStack) {
		totalCost -= dropped.cost;
	}
	redoStack.clear();

	record.cost = costOf(record);

	if (allowMerge && !undoStack.isEmpty()) {
		PagedEditRecord& top = undoStack.last();
		// Склеивается только обычный набор одним курсором: многокурсорная
		// правка восстанавливает набор курсоров целиком и не склеивается.
		if (top.mergeKind != 0 && top.mergeKind == record.mergeKind
			&& record.stamp - top.stamp <= kMergeWindowMs
			&& top.extraCursorsBefore.isEmpty() && top.extraCursorsAfter.isEmpty()
			&& record.extraCursorsBefore.isEmpty() && record.extraCursorsAfter.isEmpty()
			&& samePages(top, record)
			&& samePosition(top.cursorAfter, record.cursorBefore)) {
			// Набор страниц тот же: «до» уже сохранено началом набора,
			// достаточно обновить «после».
			for (const auto& entry : record.after) {
				bool replaced = false;
				for (auto& existing : top.after) {
					if (existing.first == entry.first) {
						existing.second = entry.second;
						replaced = true;
						break;
					}
				}
				if (!replaced) {
					top.after.append(entry);
				}
			}
			top.cursorAfter = record.cursorAfter;
			top.stamp = record.stamp;
			top.cost += record.cost;
			totalCost += record.cost;
			trim();
			return true;
		}
	}

	undoStack.append(record);
	totalCost += record.cost;
	trim();
	return true;
}

void PagedEditHistory::trim() {
	while (undoStack.size() > kMaxRecords
		|| (totalCost > kMaxCost && undoStack.size() > 1)) {
		totalCost -= undoStack.takeFirst().cost;
	}
}

bool PagedEditHistory::canUndo() const {
	return !undoStack.isEmpty();
}

bool PagedEditHistory::canRedo() const {
	return !redoStack.isEmpty();
}

int PagedEditHistory::undoCount() const {
	return undoStack.size();
}

bool PagedEditHistory::takeUndo(PagedEditRecord& record) {
	if (undoStack.isEmpty()) {
		return false;
	}
	record = undoStack.takeLast();
	redoStack.append(record);
	return true;
}

bool PagedEditHistory::takeRedo(PagedEditRecord& record) {
	if (redoStack.isEmpty()) {
		return false;
	}
	record = redoStack.takeLast();
	undoStack.append(record);
	return true;
}

QByteArray PagedEditHistory::exportState() const {
	QByteArray state;
	QDataStream out(&state, QIODevice::WriteOnly);
	out.setVersion(QDataStream::Qt_6_0);

	out << QByteArray(paged_state::historyMagic()) << paged_state::kVersion;
	out << totalCost;
	writeStack(out, undoStack);
	writeStack(out, redoStack);

	if (out.status() != QDataStream::Ok) {
		return QByteArray();
	}
	return state;
}

bool PagedEditHistory::importState(const QByteArray& state, QString* error) {
	if (error) {
		error->clear();
	}
	if (state.isEmpty()) {
		return failHistory(error, QStringLiteral("Состояние истории пусто"));
	}

	QDataStream in(state);
	in.setVersion(QDataStream::Qt_6_0);

	QByteArray magic;
	qint32 version = 0;
	in >> magic >> version;
	if (in.status() != QDataStream::Ok
		|| magic != QByteArray(paged_state::historyMagic())) {
		return failHistory(error, QStringLiteral("Неизвестный формат состояния истории"));
	}
	if (version != paged_state::kVersion) {
		return failHistory(error, QStringLiteral(
			"Несовместимая версия состояния истории: %1").arg(version));
	}

	qint64 storedCost = 0;
	in >> storedCost;
	if (in.status() != QDataStream::Ok) {
		return failHistory(error, QStringLiteral("Состояние истории обрывается"));
	}

	QList<PagedEditRecord> undo;
	QList<PagedEditRecord> redo;
	if (!readStack(in, undo, error) || !readStack(in, redo, error)) {
		return false;
	}
	if (in.status() != QDataStream::Ok) {
		return failHistory(error, QStringLiteral("Состояние истории обрывается"));
	}

	undoStack = undo;
	redoStack = redo;

	// Стоимость — производная величина: если она потерялась, пересчитываем.
	if (storedCost >= 0) {
		totalCost = storedCost;
	}
	else {
		totalCost = 0;
		for (const PagedEditRecord& record : undoStack) {
			totalCost += record.cost;
		}
		for (const PagedEditRecord& record : redoStack) {
			totalCost += record.cost;
		}
	}
	return true;
}
