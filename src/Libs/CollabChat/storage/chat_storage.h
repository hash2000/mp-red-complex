#pragma once
#include "Libs/CollabChat/chat/chat_models.h"

#include <QString>
#include <QVector>

#include <optional>

/// Абстрактное хранилище истории чата.
///
/// Библиотека не знает, где лежит история: в зашифрованной базе `collab_chat`,
/// в журнале реплики или в памяти теста. Реализация получает границу и
/// количество, а возвращает сообщения уже в том порядке, в каком их нужно
/// показать: от старых к новым.
///
/// Подгрузка идёт от новых к старым (`direction == Older`), потому что
/// пользователь сначала видит конец разговора и листает вглубь.
class IChatStorage {
public:
	virtual ~IChatStorage() = default;

	/// Идентификатор истории: у сервиса — id сервиса, у личного чата — chatId.
	virtual QString historyId() const = 0;

	/// Загрузить сообщения истории.
	///
	/// `anchorSequence == 0` и `Older` — самые новые сообщения; иначе —
	/// сообщения старее границы. Результат упорядочен от старых к новым.
	/// Пустой вектор — история закончилась или хранилище недоступно.
	virtual QVector<CollabChatEntry> load(
		const CollabChatHistoryRequest& request) = 0;

	/// Отправить текст в историю. false — ошибка, текст в error.
	virtual bool append(const QString& text, QString* error = nullptr) = 0;

	/// Всего сообщений в истории, если хранилище умеет это быстро.
	/// nullopt — неизвестно, ограничение глубины работает по загруженному.
	virtual std::optional<int> totalCount() const {
		return std::nullopt;
	}
};
