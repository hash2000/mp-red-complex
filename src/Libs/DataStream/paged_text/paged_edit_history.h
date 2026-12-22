#pragma once
#include "Libs/DataStream/paged_text/paged_document_buffer.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

/// Позиция курсора и якоря выделения до или после правки.
struct PagedCursorState {
	int line = 0;
	int column = 0;
	int anchorLine = 0;
	int anchorColumn = 0;
};

/// Одна правка: снимки затронутых страниц до и после.
///
/// Снимок чистой страницы не содержит текста (см. PagedPageSnapshot), поэтому
/// отмена правки, выбросившей тысячи страниц, стоит несколько байт на страницу.
struct PagedEditRecord {
	QVector<QPair<int, PagedPageSnapshot>> before;
	QVector<QPair<int, PagedPageSnapshot>> after;
	/// Основной курсор (последний, к которому применялись действия).
	PagedCursorState cursorBefore;
	PagedCursorState cursorAfter;
	/// Остальные курсоры многокурсорного режима (без основного).
	QVector<PagedCursorState> extraCursorsBefore;
	QVector<PagedCursorState> extraCursorsAfter;
	/// Вид простой правки для склейки набора: 1 — вставка символа,
	/// 2 — Backspace, 3 — Delete. 0 — не склеивается.
	int mergeKind = 0;
	qint64 stamp = 0;
	qint64 cost = 0;
};

/// История правок с отменой и повтором.
///
/// Набор подряд идущих односимвольных правок склеивается в одну запись
/// (как в обычном редакторе): три набранных символа отменяются одним
/// нажатием, а не тремя. Склейка возможна только когда набор затронутых
/// страниц не меняется — иначе снимок «до» оказался бы неполным.
class PagedEditHistory {
public:
	static constexpr int kMaxRecords = 200;
	static constexpr qint64 kMaxCost = 64 * 1024 * 1024;
	static constexpr qint64 kMergeWindowMs = 1200;

	void clear();
	bool push(PagedEditRecord record, bool allowMerge);
	bool canUndo() const;
	bool canRedo() const;
	int undoCount() const;

	/// Забрать запись для отмены; она остаётся в истории (стек повтора).
	bool takeUndo(PagedEditRecord& record);
	/// Забрать запись для повтора.
	bool takeRedo(PagedEditRecord& record);

	/// Состояние истории для восстановления после перезапуска приложения:
	/// стеки отмены и повтора со снимками страниц и позициями курсоров.
	///
	/// Формат версионирован, снимки чистых страниц текста не несут, поэтому
	/// состояние остаётся компактным: текст читается из файла или из
	/// состояния буфера (`PagedDocumentBuffer::exportState`).
	/// Пустой результат — состояние собрать не удалось.
	QByteArray exportState() const;
	/// Восстановить состояние, собранное `exportState()`. false — состояние
	/// повреждено или несовместимо по версии; в этом случае история остаётся
	/// прежней.
	bool importState(const QByteArray& state, QString* error = nullptr);

	/// Привести снимки истории к явному содержимому.
	///
	/// Чистый снимок страницы текста не хранит: он означает «читать из
	/// файла-источника». Сохранение перезаписывает файл, поэтому перед
	/// записью такие снимки нужно зафиксировать текстом — иначе отмена
	/// правки после сохранения вернула бы уже записанное содержимое.
	/// Вызывать до записи файла; после пересчёта стоимости история
	/// укладывается в `kMaxCost`.
	void materializeSnapshots(
		const std::function<PagedPageSnapshot(int page, const PagedPageSnapshot&)>& fix);

	/// Отметить, что текущее содержимое снова совпадает с файлом.
	///
	/// Вызывать после успешной записи: верхняя запись стека отмены
	/// заканчивается текущим состоянием, поэтому её снимки «после» снова
	/// становятся чистыми (читаются из файла) и занимают почти ничего.
	void markCurrentClean();

private:
	static qint64 costOf(const PagedEditRecord& record);
	static bool samePages(const PagedEditRecord& left, const PagedEditRecord& right);
	static bool samePosition(const PagedCursorState& left, const PagedCursorState& right);
	void trim();

	QList<PagedEditRecord> undoStack;
	QList<PagedEditRecord> redoStack;
	qint64 totalCost = 0;
};
