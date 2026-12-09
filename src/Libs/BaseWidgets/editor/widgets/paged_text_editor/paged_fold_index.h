#pragma once
#include "Libs/DataStream/paged_text/paged_document_buffer.h"

#include <QRegularExpression>
#include <QString>
#include <QVector>

#include <atomic>
#include <memory>

/// Блок текста от `start` до `end` включительно.
struct PagedFoldRange {
	int startLine = 0;
	int endLine = 0;
	/// Язык содержимого блока (`css`, `javascript`); пусто — язык документа.
	QString language;
	/// Блок найден внутри встроенного CSS/JS (а не сам тег style/script).
	bool embeddedContent = false;
};

/// Правило сворачивания: пара шаблонов start/end.
struct PagedFoldRule {
	QRegularExpression start;
	QRegularExpression end;
};

/// Способы поиска блоков. Язык может включать несколько режимов.
struct PagedFoldConfig {
	bool rules = false;
	bool brackets = false;
	bool indent = false;
	bool xml = false;
	bool fences = false;
	/// Искать блоки CSS/JS внутри HTML (для fold_mode=xml).
	bool embedded = true;
	QVector<PagedFoldRule> rulePatterns;
};

/// Состояние разбора на границе строки. Хранится в контрольных точках,
/// чтобы после правки продолжить скан с ближайшей точки, а не с начала.
struct PagedFoldState {
	QVector<int> ruleStarts;
	QVector<QString> xmlNames;
	QVector<int> xmlStarts;
	QVector<QPair<int, int>> indentStack;
	QVector<QChar> bracketChars;
	QVector<int> bracketStarts;
	int fenceStart = -1;
	int lastMeaningfulLine = -1;
	bool inXmlComment = false;
	bool inCdata = false;
	bool inBlockComment = false;
	QChar quote;

	bool operator==(const PagedFoldState& other) const;
	/// Сдвинуть строки открытых блоков, начавшихся не раньше `from`.
	void shiftLines(int from, int delta);
};

struct PagedFoldCheckpoint {
	int line = 0;
	PagedFoldState state;
};

struct PagedFoldIndex {
	QVector<PagedFoldRange> ranges;
	QVector<PagedFoldCheckpoint> checkpoints;
};

/// Схлопнуть вложенные блоки в один внешний диапазон. Нужно для режима,
/// когда вложенные блоки не показываются отдельно, и для расчёта скрытых
/// строк (иначе вложенный блок посчитался бы дважды).
QVector<PagedFoldRange> collapseNestedRanges(QVector<PagedFoldRange> ranges);

/// Полный проход по документу. Выполняется в фоне; `cancel` позволяет
/// прервать скан, если пользователь продолжил печатать.
PagedFoldIndex buildFoldIndex(PagedDocumentBuffer buffer,
	const PagedFoldConfig& config, int lineCount,
	const std::shared_ptr<std::atomic_bool>& cancel);

/// Инкрементальное обновление: сдвигает прежние диапазоны и продолжает
/// разбор с контрольной точки перед правкой. Если состояние не совпало
/// ни с одной следующей точкой, возвращает пустой индекс — вызывающий
/// делает полный `buildFoldIndex`.
PagedFoldIndex updateFoldIndex(PagedDocumentBuffer buffer,
	const PagedFoldConfig& config, int lineCount,
	const PagedFoldIndex& previous, int editedLine, int lineDelta,
	const std::shared_ptr<std::atomic_bool>& cancel);
