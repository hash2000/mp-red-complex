#pragma once
#include "Libs/BaseWidgets/formatted_list/formatted_block_widget.h"
#include "Libs/CollabChat/chat/chat_theme.h"

#include <QString>
#include <QWidget>

#include <memory>

class ChatHistoryModel;
class ChatHistoryView;
class ChatInput;
class LanguageService;

/// Составной виджет чата: история сообщений и строка ввода.
///
/// Виджет знает только модель истории и `IChatStorage` за ней: отправка
/// сообщения уходит в хранилище, а сетью занимается модуль, который передал
/// это хранилище. Так библиотека остаётся независимой от транспортного слоя,
/// а документ модуля связывает её с сетевой инфраструктурой.
class ChatWidget : public QWidget {
	Q_OBJECT

public:
	explicit ChatWidget(QWidget* parent = nullptr);
	~ChatWidget() override;

	/// Подключить модель истории. Виджет не владеет моделью.
	void setModel(ChatHistoryModel* model);
	ChatHistoryModel* model() const;

	void setTheme(const ChatTheme& theme);
	const ChatTheme& theme() const;

	/// Автор текущего пользователя: его сообщения показываются справа.
	void setOwnAuthor(const QString& author);
	QString ownAuthor() const;

	/// Подключить подсветку и поставщик стикеров.
	void setLanguageService(const LanguageService* service);

	/// Полный контекст блоков истории (тема, подсветка, стикеры).
	void setBlockContext(const FormattedBlockContext& context);
	const FormattedBlockContext& blockContext() const;

	/// Высота, которую виджет хотел бы занять целиком.
	int preferredHeight() const;

	/// Текущий текст строки ввода (markdown).
	QString inputText() const;
	/// Положить текст в строку ввода.
	void setInputText(const QString& text);

signals:
	/// Пользователь отправил сообщение: текст уже проверен и обрезан.
	void messageSubmitted(const QString& text);
	/// Пользователь просит открыть внешний редактор с этим текстом.
	void editRequested(const QString& text);
	/// Подгрузка истории вглубь по прокрутке.
	void olderRequested();
	/// Статус для строки состояния документа.
	void statusMessage(const QString& message, bool error);

public slots:
	/// Перечитать историю с конца.
	void refresh();

private:
	void submit(const QString& text);
	void openEditor(const QString& text);

	class Private;
	std::unique_ptr<Private> d;
};
