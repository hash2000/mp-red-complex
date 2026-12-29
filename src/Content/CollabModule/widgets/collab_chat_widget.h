#pragma once
#include "Content/CollabModule/chat/chat_theme.h"
#include "Libs/Net/net_types.h"

#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;
class QEvent;
class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class LanguageService;
class StickerPackService;

/// Чат сервиса: виджет `ChatWidget` с сетевой начинкой.
///
/// Всё, что не про сеть, живёт вне модуля: лента, карточки сообщений, строка
/// ввода. Здесь только связь с коллаборацией — хранилище поверх журнала,
/// подписка на входящие сообщения, тема и внешний редактор сообщения.
class CollabChatWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabChatWidget(CollabHostService* host, const QString& serviceId,
		const QString& chatId = {}, LanguageService* languages = nullptr,
		QWidget* parent = nullptr);
	~CollabChatWidget() override;

	/// Перечитать историю и заголовок комнаты.
	void refresh();
	/// Обновить только заголовок комнаты без перезагрузки модели ленты.
	void refreshTitle();
	/// Узел-хост комнаты для резолва дескриптора удалённого сервиса.
	void setCollabHostPeer(const PeerId& hostPeer);

	/// Тема оформления. Читает её документ: у виджета нет профиля, а документ
	/// знает, откуда взять `path.theme`.
	void setTheme(const ChatTheme& theme);
	const ChatTheme& theme() const;

	/// Положить текст в строку ввода (после внешнего редактора).
	void setInputText(const QString& text);
	/// Дописать текст к тому, что уже набрано в строке ввода.
	void appendMessageText(const QString& text);

	/// Открыть своё сообщение в режиме правки строки ввода.
	bool startEditMessage(const QString& messageId);
	void cancelEditMessage();
	QString editingMessageId() const;
	/// Сразу применить правку/удаление своего сообщения через хранилище чата.
	bool editMessage(const QString& messageId, const QString& text,
		QString* error = nullptr);
	bool deleteMessage(const QString& messageId, QString* error = nullptr);

	/// Подключить сервис стикер-паков (пикер стикеров и отрисовка `:пак/имя:`).
	void setStickerService(StickerPackService* service);
	StickerPackService* stickerService() const;

signals:
	void statusMessage(const QString& message, bool error);
	/// Пользователь просит открыть внешний редактор сообщения.
	void editRequested(const QString& text);
	/// Пользователь просит открыть документ управления стикер-паками.
	void manageStickerPacksRequested();

protected:
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	/// Перехват перетаскивания файлов на любом дочернем виджете чата до его
	/// собственного обработчика или глобального обработчика документов.
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	bool handleFileDrag(QEvent* event);
	void shareChat();

	class Private;
	std::unique_ptr<Private> d;
};
