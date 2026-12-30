#pragma once
#include "Libs/ChatWidgets/chat_features.h"
#include "Libs/ChatWidgets/chat_theme.h"
#include "Libs/Feed/feed/feed_block_widget.h"

#include <QString>
#include <QWidget>

#include <memory>

class ChatFeedView;
class ChatInput;
class LanguageService;

namespace Feed {
class Model;
}

/// Составной виджет чата: история сообщений и строка ввода.
///
/// Виджет знает модель истории ленты и ничего не знает о сети: отправка
/// сообщения уходит в хранилище модели, а транспортом занимается модуль,
/// который это хранилище подставил. Так чат остаётся обычным потребителем
/// `Libs/Feed`, а документ модуля связывает его с сетевым слоем.
class ChatWidget : public QWidget {
	Q_OBJECT

public:
	explicit ChatWidget(QWidget* parent = nullptr);
	~ChatWidget() override;

	/// Подключить модель истории. Виджет не владеет моделью.
	void setModel(Feed::Model* model);
	Feed::Model* model() const;

	void setTheme(const ChatTheme& theme);
	const ChatTheme& theme() const;

	/// Автор текущего пользователя: по нему сообщения делятся на свои и чужие.
	void setOwnAuthor(const QString& author);
	QString ownAuthor() const;

	/// Подключить подсветку: она нужна и блокам кода в истории, и вводу.
	void setLanguageService(const LanguageService* service);

	/// Полный контекст блоков истории (тема, подсветка, стикеры).
	void setBlockContext(const Feed::BlockContext& context);
	const Feed::BlockContext& blockContext() const;

	/// Строка ввода (для подключения медиа-обработчиков и пикеров снаружи).
	ChatInput* inputWidget() const;

	/// Возможности UI чата: проксируются строке ввода и режиму правки.
	void setFeatures(const ChatFeatures& features);
	ChatFeatures features() const;

	/// Высота, которую виджет хотел бы занять целиком.
	int preferredHeight() const;

	/// Текущий текст строки ввода (markdown).
	QString inputText() const;
	/// Положить текст в строку ввода.
	void setInputText(const QString& text);
	/// Очистить строку ввода (после успешной отправки).
	void clearInput();
	/// Показать или скрыть панель режима правки сообщения над строкой ввода.
	void setEditMode(bool active);
	bool isEditMode() const;

signals:
	/// Пользователь отправил сообщение: обрезанный текст и markdown вложений.
	void messageSubmitted(const QString& text);
	/// Пользователь выбрал стикер для немедленной отправки отдельным сообщением.
	void stickerSubmitted(const QString& token);
	/// Пользователь просит открыть внешний редактор с этим текстом.
	void editRequested(const QString& text);
	/// Подгрузка истории вглубь по прокрутке.
	void olderRequested();
	/// Статус для строки состояния документа.
	void statusMessage(const QString& message, bool error);
	/// Пользователь нажал «Отмена» на панели правки сообщения.
	void cancelEditRequested();

public slots:
	/// Перечитать историю с конца.
	void refresh();

private:
	void submit(const QString& text);

	class Private;
	std::unique_ptr<Private> d;
};
