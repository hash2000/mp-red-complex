#pragma once
#include "Content/CollabModule/chat/chat_theme.h"
#include "Libs/Feed/feed/feed_view.h"

#include <QHash>
#include <QString>

#include <memory>

namespace Feed {
class Model;
}

/// Лента истории чата.
///
/// Расширяет общую `Feed::View`: превращает сообщения модели в записи ленты —
/// шапку (время и ник) и тело (разобранный markdown) — и держит историю
/// прижатой к строке ввода. Подгрузку вглубь запускает прокрутка: пока
/// пользователь не ушёл в старые сообщения, никаких запросов нет.
///
/// Сама лента остаётся переиспользуемой: чат — лишь один из её потребителей.
class ChatFeedView : public Feed::View {
	Q_OBJECT

public:
	explicit ChatFeedView(QWidget* parent = nullptr);
	~ChatFeedView() override;

	void setTheme(const ChatTheme& theme);
	const ChatTheme& theme() const;

	/// Подключить модель истории. Вид пересобирает ленту сам.
	void setModel(Feed::Model* model);
	Feed::Model* model() const;

	/// Показать сообщение как «своё» (другая полоса и цвет автора).
	void setOwnAuthor(const QString& author);
	QString ownAuthor() const;

signals:
	/// Пользователь долистал до конца истории и она ещё не вся загружена.
	void olderRequested();

private:
	void applyBlockContext();
	void rebuildAll();
	void prependMissing();
	Feed::Entry toEntry(const Feed::Entry& entry) const;

	class Private;
	std::unique_ptr<Private> d;
};
