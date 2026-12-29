#pragma once
#include "Libs/Feed/feed/feed_types.h"

#include <QString>
#include <QVector>

#include <optional>

namespace Feed {

/// Абстрактное хранилище истории ленты.
///
/// Библиотека не знает, откуда берутся записи: из журнала реплики, базы
/// сервиса, файла или памяти теста. Реализация получает границу и количество,
/// а возвращает записи уже в порядке от старых к новым.
///
/// Запись — единица истории: чат отдаёт сообщение, журнал — строку, отчёт —
/// раздел. Как запись выглядит на экране, решает потребитель.
class IFeedStorage {
public:
	virtual ~IFeedStorage() = default;

	/// Идентификатор истории: у сервиса — id сервиса, у личного чата — его id.
	virtual QString historyId() const = 0;

	/// Загрузить записи истории.
	///
	/// `anchorSequence == 0` и `Direction::Older` — самые новые записи; иначе
	/// записи старее границы. Результат упорядочен от старых к новым.
	/// Пустой вектор — история закончилась или хранилище недоступно.
	virtual QVector<Entry> load(const Request& request) = 0;

	/// Всего записей в истории, если хранилище умеет это быстро.
	/// nullopt — неизвестно, ограничение глубины работает по загруженному.
	virtual std::optional<int> totalCount() const {
		return std::nullopt;
	}
};

} // namespace Feed
