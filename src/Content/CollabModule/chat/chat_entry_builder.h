#pragma once
#include "Content/CollabModule/chat/chat_theme.h"
#include "Content/CollabModule/chat/collab_chat_message.h"
#include "Libs/Feed/feed/feed_types.h"

/// Сборка записи ленты из сообщения чата.
///
/// Библиотека `Libs/Feed` показывает карточки, но не знает, откуда они берутся
/// и как связаны между собой. Чат собирает сообщение сам: сначала карточка
/// шапки (время и ник), затем карточка тела — разобранный markdown. Стили
/// карточек тоже приходят из темы чата, поэтому лента остаётся общим
/// средством показа, а вид сообщения решает модуль.
namespace Feed {
class IFeedCardFormat;
}

namespace CollabChat {

/// Оформление карточек сообщения в терминах ленты.
struct EntryStyle {
	Feed::CardStyle bubble;
	Feed::CardStyle header;
	int subtitleMinChars = 5;
};

/// Собрать запись ленты для сообщения.
///
/// `own` — автор сообщения совпадает с текущим пользователем: свои сообщения
/// получают акцентный цвет, но остаются на месте, а не уезжают к другому краю:
/// сдвиг отнял бы ширину у текста. `format` — формат карточки от виджета чата,
/// которым разбирается текст сообщения.
Feed::Entry buildEntry(const CollabChatMessage& message, qint64 sequence,
	const ChatTheme& theme, bool own, const Feed::IFeedCardFormat& format);

/// Оформление карточек для сообщения: тема знает цвета, но не знает, своё
/// сообщение или чужое.
EntryStyle entryStyle(const ChatTheme& theme, const QColor& accent, bool own);

} // namespace CollabChat
