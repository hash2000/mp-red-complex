#include "Content/CollabModule/chat/chat_entry_builder.h"

#include "Libs/Engine/scripting/parser/markdown/markdown.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QLocale>

namespace {

/// Время сообщения: сегодня — только время, вчера — «вчера», дальше — дата.
///
/// Шапка должна отвечать на вопрос «когда это было», не занимая места
/// календарём. Полная дата нужна только старым сообщениям.
QString formatTimestamp(qint64 timestampMs) {
	if (timestampMs <= 0) {
		return {};
	}

	const QDateTime moment = QDateTime::fromMSecsSinceEpoch(timestampMs);
	const QDate date = moment.date();
	const QDate today = QDate::currentDate();
	if (date == today) {
		return moment.time().toString(QStringLiteral("HH:mm"));
	}
	if (date == today.addDays(-1)) {
		return QStringLiteral("вчера %1").arg(
			moment.time().toString(QStringLiteral("HH:mm")));
	}

	return QStringLiteral("%1 %2").arg(
		QLocale().toString(date, QLocale::ShortFormat),
		moment.time().toString(QStringLiteral("HH:mm")));
}

QString displayAuthor(const CollabChatMessage& message) {
	return message.authorName.isEmpty() ? message.author : message.authorName;
}

/// Номер цвета участника: из сообщения, а если его нет — по устойчивому хешу
/// автора, чтобы цвет не прыгал между перерисовками.
int participantColorIndex(const CollabChatMessage& message,
	const ChatTheme& theme) {
	if (message.color >= 0) {
		return message.color;
	}

	const QByteArray hash = QCryptographicHash::hash(message.author.toUtf8(),
		QCryptographicHash::Sha1);
	if (hash.size() < 2) {
		return 0;
	}

	return ((static_cast<quint8>(hash.at(0)) << 8)
		| static_cast<quint8>(hash.at(1))) % qMax(1, theme.participantColors.size());
}

} // namespace

namespace CollabChat {

EntryStyle entryStyle(const ChatTheme& theme, const QColor& accent, bool own) {
	EntryStyle style;
	style.bubble = theme.bubbleStyle(own);
	style.header = theme.headerStyle(accent);
	style.subtitleMinChars = 5;
	return style;
}

Feed::Entry buildEntry(const CollabChatMessage& message, qint64 sequence,
	const ChatTheme& theme, bool own) {
	Feed::Entry entry;
	entry.id = message.id;
	entry.sequence = sequence;
	// Свои сообщения не сдвигаются от края: сдвиг отнимал бы ширину у текста,
	// а отличает их цвет и полоса шапки, а не положение.
	entry.alignment = Qt::AlignLeft;
	entry.widthRatio = theme.bubbleWidthRatio;

	const QColor accent = own
		? theme.ownAccent : theme.participantColor(participantColorIndex(message,
			theme));
	const EntryStyle style = entryStyle(theme, accent, own);

	// Шапка: время и ник. Время одной ширины у всех, поэтому ники
	// выстраиваются в ровный столбец и не налезают на дату.
	Feed::Card header;
	header.id = message.id + QStringLiteral("#header");
	header.title = displayAuthor(message);
	header.subtitle = formatTimestamp(message.timestampMs);
	header.titleInline = true;
	header.subtitleMinChars = style.subtitleMinChars;
	header.subtitleColor = theme.timeText;
	header.titleColor = accent;
	header.style = style.header;
	header.data = QVariant::fromValue(message);
	entry.cards.append(header);

	// Тело: текст сообщения разбирает общий парсер markdown. Блоки собирает
	// лента — чат не строит виджеты сам, поэтому то же сообщение можно
	// показать в журнале или отчёте.
	Feed::Card body;
	body.id = message.id + QStringLiteral("#body");
	body.blocks = Markdown::parse(message.text);
	body.style = style.bubble;
	body.data = QVariant::fromValue(message);
	entry.cards.append(body);

	entry.data = QVariant::fromValue(message);
	return entry;
}

} // namespace CollabChat
