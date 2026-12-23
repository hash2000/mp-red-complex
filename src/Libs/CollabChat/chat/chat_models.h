#pragma once
#include "Libs/BaseWidgets/formatted_list/formatted_blocks.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

/// Сообщение чата в представлении библиотеки.
///
/// Сеть и хранилище знают о сообщении ровно то, что нужно для доставки:
/// идентификатор, автора и текст. Всё остальное — разбор markdown в блоки,
/// подпись автора, время и принадлежность «моё/чужое» — вычисляет модель
/// библиотеки, поэтому виджету не нужно ничего додумывать.
struct CollabChatMessage {
	QString id;
	QString author;
	QString authorName;
	/// Исходный текст сообщения: markdown, который разбирает `blocks`.
	QString text;
	qint64 timestampMs = 0;
	/// Номер цвета участника в палитре темы (-1 — не назначен).
	int color = -1;
	/// Автор сообщения — текущий пользователь.
	bool own = false;
	/// Разобранное содержимое. Пусто — текст ещё не разобран.
	FormattedBlocks::BlockList blocks;
};

/// Запись истории для модели: сообщение и его место в журнале.
///
/// `sequence` растёт от старых к новым и не меняется, даже когда список
/// обрезается ограничением глубины. По нему модель понимает, что подгрузка
/// вернула уже показанные сообщения.
struct CollabChatEntry {
	CollabChatMessage message;
	qint64 sequence = 0;
};

/// Направление загрузки истории.
///
/// Журнал отдаёт сообщения от новых к старым, а список показывает их снизу
/// вверх. Поэтому «старее» — это вглубь истории, а «новее» — к строке ввода.
enum class CollabChatDirection {
	Older,
	Newer,
};

/// Запрос истории: сколько сообщений и от какой границы.
struct CollabChatHistoryRequest {
	/// Сообщения старее этой границы (или новее — по направлению).
	/// 0 при `Older` — самые новые, при `Newer` — самые старые.
	qint64 anchorSequence = 0;
	int limit = 100;
	CollabChatDirection direction = CollabChatDirection::Older;
};

/// Настройки представления истории.
struct CollabChatHistoryOptions {
	/// Максимальная глубина отображаемой истории. Старые сообщения
	/// отбрасываются, чтобы длинный чат не раздувал память.
	int maxDepth = 1000;
	/// Сколько сообщений запрашивать за один шаг подгрузки.
	int pageSize = 100;
};
