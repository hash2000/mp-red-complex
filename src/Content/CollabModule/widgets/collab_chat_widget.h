#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;
class LanguageService;

/// Чат сервиса: виджет библиотеки `Libs/CollabChat` с сетевой начинкой.
///
/// Всё, что не про сеть, живёт в библиотеке: история, раскладка, строка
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
	/// Перечитать тему оформления из профиля.
	void reloadTheme();

	/// Положить текст в строку ввода (после внешнего редактора).
	void setInputText(const QString& text);
	/// Дописать текст к тому, что уже набрано в строке ввода.
	void appendMessageText(const QString& text);

signals:
	void statusMessage(const QString& message, bool error);
	/// Пользователь просит открыть внешний редактор сообщения.
	void editRequested(const QString& text);

private:
	void sendMessage(const QString& text);
	void shareChat();

	class Private;
	std::unique_ptr<Private> d;
};
