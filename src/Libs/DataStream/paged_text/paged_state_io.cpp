#include "Libs/DataStream/paged_text/paged_state_io.h"

#include <QStringList>

const char* paged_state::bufferMagic() {
	return "PTBS";
}

const char* paged_state::historyMagic() {
	return "PTEH";
}

void paged_state::writeLines(QDataStream& out, const QStringList& lines) {
	out << static_cast<quint32>(lines.size());
	for (const QString& line : lines) {
		out << line;
	}
}

bool paged_state::readLines(QDataStream& in, QStringList& lines, QString* error) {
	lines.clear();

	quint32 count = 0;
	in >> count;
	if (in.status() != QDataStream::Ok) {
		if (error) {
			*error = QStringLiteral("Состояние обрывается на счётчике строк");
		}
		return false;
	}
	if (count > kMaxSnapshotLines) {
		if (error) {
			*error = QStringLiteral("Недопустимое число строк в снимке: %1")
				.arg(count);
		}
		return false;
	}
	lines.reserve(static_cast<int>(count));
	for (quint32 i = 0; i < count; i++) {
		QString line;
		in >> line;
		if (in.status() != QDataStream::Ok) {
			if (error) {
				*error = QStringLiteral("Состояние обрывается на строке %1").arg(i);
			}
			return false;
		}
		lines.append(line);
	}

	return true;
}

void paged_state::writeSnapshot(QDataStream& out, const PagedPageSnapshot& snapshot) {
	out << snapshot.dirty << snapshot.newline;
	if (snapshot.dirty) {
		writeLines(out, snapshot.lines);
	}
}

bool paged_state::readSnapshot(QDataStream& in, PagedPageSnapshot& snapshot,
	QString* error) {
	snapshot = PagedPageSnapshot();

	bool dirty = false;
	QString newline;
	in >> dirty >> newline;
	if (in.status() != QDataStream::Ok) {
		if (error) {
			*error = QStringLiteral("Состояние обрывается на заголовке снимка");
		}
		return false;
	}

	snapshot.dirty = dirty;
	// Снимок всегда несёт готовое содержимое страницы: модель истории не
	// читает файл, а восстанавливает страницу целиком.
	snapshot.loaded = true;
	snapshot.newline = newline;

	if (!dirty) {
		return true;
	}

	QStringList lines;
	if (!readLines(in, lines, error)) {
		return false;
	}
	snapshot.lines = lines;
	return true;
}

void paged_state::writePageEntry(QDataStream& out,
	const QPair<int, PagedPageSnapshot>& entry) {
	out << static_cast<qint32>(entry.first);
	writeSnapshot(out, entry.second);
}

bool paged_state::readPageEntry(QDataStream& in,
	QPair<int, PagedPageSnapshot>& entry, QString* error) {
	qint32 page = -1;
	in >> page;
	if (in.status() != QDataStream::Ok || page < 0) {
		if (error) {
			*error = QStringLiteral("Недопустимый номер страницы в истории: %1")
				.arg(page);
		}
		return false;
	}

	PagedPageSnapshot snapshot;
	if (!readSnapshot(in, snapshot, error)) {
		return false;
	}

	entry.first = page;
	entry.second = snapshot;
	return true;
}

void paged_state::writeCursor(QDataStream& out, const PagedCursorState& cursor) {
	out << static_cast<qint32>(cursor.line)
		<< static_cast<qint32>(cursor.column)
		<< static_cast<qint32>(cursor.anchorLine)
		<< static_cast<qint32>(cursor.anchorColumn);
}

bool paged_state::readCursor(QDataStream& in, PagedCursorState& cursor,
	QString* error) {
	qint32 line = 0;
	qint32 column = 0;
	qint32 anchorLine = 0;
	qint32 anchorColumn = 0;
	in >> line >> column >> anchorLine >> anchorColumn;
	if (in.status() != QDataStream::Ok) {
		if (error) {
			*error = QStringLiteral("Состояние обрывается на позиции курсора");
		}
		return false;
	}
	if (line < 0 || column < 0 || anchorLine < 0 || anchorColumn < 0) {
		if (error) {
			*error = QStringLiteral("Недопустимая позиция курсора в истории");
		}
		return false;
	}

	cursor.line = line;
	cursor.column = column;
	cursor.anchorLine = anchorLine;
	cursor.anchorColumn = anchorColumn;
	return true;
}

void paged_state::writeCursors(QDataStream& out,
	const QVector<PagedCursorState>& cursors) {
	out << static_cast<quint32>(cursors.size());
	for (const PagedCursorState& cursor : cursors) {
		writeCursor(out, cursor);
	}
}

bool paged_state::readCursors(QDataStream& in,
	QVector<PagedCursorState>& cursors, QString* error) {
	cursors.clear();

	quint32 count = 0;
	in >> count;
	if (in.status() != QDataStream::Ok || count > kMaxSnapshotLines) {
		if (error) {
			*error = QStringLiteral("Недопустимое число курсоров в истории: %1")
				.arg(count);
		}
		return false;
	}

	cursors.reserve(static_cast<int>(count));
	for (quint32 i = 0; i < count; i++) {
		PagedCursorState cursor;
		if (!readCursor(in, cursor, error)) {
			return false;
		}
		cursors.append(cursor);
	}

	return true;
}
