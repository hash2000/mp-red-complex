#pragma once
#include "Libs/BaseWidgets/formatted_list/formatted_list_view.h"
#include "Libs/CollabChat/chat/chat_history_model.h"
#include "Libs/CollabChat/chat/chat_theme.h"

#include <QHash>

/// Список истории чата.
///
/// Расширяет общий `FormattedListView`: превращает сообщения модели в
/// элементы списка (шапка «автор · время» и блоки markdown), включает
/// подгрузку вглубь истории по прокрутке и держит историю прижатой к строке
/// ввода. Сам список остаётся переиспользуемым: чат — лишь один из его
/// потребителей.
class ChatHistoryView : public FormattedListView {
	Q_OBJECT

public:
	explicit ChatHistoryView(QWidget* parent = nullptr);
	~ChatHistoryView() override;

	void setTheme(const ChatTheme& theme);
	const ChatTheme& theme() const;

	/// Подключить модель истории. Вид пересобирает список сам.
	void setModel(ChatHistoryModel* model);
	ChatHistoryModel* model() const;

	/// Показать сообщение как «своё» (пузырь другого цвета).
	void setOwnAuthor(const QString& author);
	QString ownAuthor() const;

signals:
	/// Пользователь долистал до конца истории и она ещё не вся загружена.
	void olderRequested();

private:
	class Private;
	std::unique_ptr<Private> d;
};
