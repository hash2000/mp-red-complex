#pragma once
#include "Libs/CollabChat/chat/chat_models.h"

#include <QObject>
#include <QString>
#include <QVector>

#include <memory>

class IChatStorage;

/// Модель истории чата.
///
/// Держит загруженную часть истории (не больше `maxDepth` сообщений),
/// подгружает её страницами от новых к старым и сообщает представлению о
/// каждом изменении. Модель не знает ни о виджетах, ни о сети: хранилище
/// подставляется снаружи, поэтому одна и та же модель работает с базой,
/// журналом реплики и памятью.
///
/// Порядок в модели — от старых к новым: так удобнее и представлению, которое
/// рисует историю снизу вверх, и ограничению глубины (отбрасываются первые).
class ChatHistoryModel : public QObject {
	Q_OBJECT

public:
	explicit ChatHistoryModel(QObject* parent = nullptr);
	~ChatHistoryModel() override;

	/// Подключить хранилище. Модель забирает историю из него при `reload()`.
	void setStorage(std::unique_ptr<IChatStorage> storage);
	IChatStorage* storage() const;

	void setOptions(const CollabChatHistoryOptions& options);
	const CollabChatHistoryOptions& options() const;

	/// Перечитать историю с конца: самая свежая страница сообщений.
	void reload();
	/// Подгрузить более старые сообщения (прокрутка вглубь истории).
	/// false — история закончилась или загрузка уже идёт.
	bool loadOlder();
	/// Загрузить всё, что помещается в ограничение глубины.
	void loadAll();

	/// Сообщения от старых к новым.
	const QVector<CollabChatEntry>& entries() const;
	int count() const;
	bool isEmpty() const;

	/// Есть ли ещё не загруженные сообщения вглубь истории.
	bool hasOlder() const;
	/// Идёт ли загрузка страницы.
	bool isLoading() const;

	/// Есть ли такое сообщение в загруженной истории.
	bool containsMessage(const QString& id) const;

	/// Добавить сообщение в конец (пришло от сети или отправлено нами).
	/// Возвращает false, если такое сообщение уже есть.
	bool appendMessage(const CollabChatMessage& message);
	/// Отправить текст в хранилище. При успехе сообщение приходит сигналом
	/// хранилища или добавляется моделью, если хранилище его не вернуло.
	bool sendMessage(const QString& text, QString* error = nullptr);

	/// Ограничение глубины: лишние старые сообщения отбрасываются.
	void trimToDepth();

signals:
	/// История перечитана целиком: представлению нужно пересобрать список.
	void reset();
	/// В начало добавлена пачка старых сообщений.
	void olderLoaded(int addedCount);
	/// В конец добавлено сообщение.
	void messageAppended(const CollabChatEntry& entry);
	/// Старые сообщения отброшены ограничением глубины.
	void messagesTrimmed(int removedCount);
	void loadingChanged(bool loading);
	/// Состояние истории: отправка, ошибки, пустота.
	void statusMessage(const QString& message, bool error);

private:
	class Private;
	std::unique_ptr<Private> d;
};
