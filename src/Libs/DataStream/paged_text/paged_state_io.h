#pragma once
#include "Libs/DataStream/paged_text/paged_edit_history.h"

#include <QDataStream>
#include <QPair>
#include <QString>
#include <QVector>

/// Общие части формата состояния страничной модели и истории правок.
///
/// Состояние буфера и история сериализуются одинаковыми примитивами: снимок
/// страницы, пара «номер страницы + снимок» и позиция курсора. Вынесены в
/// отдельный модуль, чтобы обе структуры не расходились в формате и чтобы
/// проверки на порчу данных были в одном месте.
namespace paged_state {

/// Версия формата состояния буфера и истории правок.
constexpr qint32 kVersion = 1;

/// Предел числа строк в одном снимке при чтении. Защита от порченого
/// состояния: правдоподобный снимок страницы столько строк не содержит,
/// а доверять счётчику из внешних данных нельзя.
constexpr quint32 kMaxSnapshotLines = 10 * 1000 * 1000;

/// Сигнатура состояния буфера (`PagedDocumentBuffer::exportState`).
const char* bufferMagic();
/// Сигнатура состояния истории (`PagedEditHistory::exportState`).
const char* historyMagic();

/// Список строк с явным счётчиком. При чтении счётчик проверяется до
/// выделения памяти: доверять внешним данным нельзя.
void writeLines(QDataStream& out, const QStringList& lines);
bool readLines(QDataStream& in, QStringList& lines, QString* error);

/// Снимок страницы: признак изменённости, перевод строки и строки только для
/// изменённой страницы (чистая читается из файла и текста не хранит).
void writeSnapshot(QDataStream& out, const PagedPageSnapshot& snapshot);
bool readSnapshot(QDataStream& in, PagedPageSnapshot& snapshot, QString* error);

/// Пара «номер страницы + снимок» — запись истории правок.
void writePageEntry(QDataStream& out, const QPair<int, PagedPageSnapshot>& entry);
bool readPageEntry(QDataStream& in, QPair<int, PagedPageSnapshot>& entry,
	QString* error);

void writeCursor(QDataStream& out, const PagedCursorState& cursor);
bool readCursor(QDataStream& in, PagedCursorState& cursor, QString* error);

void writeCursors(QDataStream& out, const QVector<PagedCursorState>& cursors);
bool readCursors(QDataStream& in, QVector<PagedCursorState>& cursors,
	QString* error);

} // namespace paged_state
