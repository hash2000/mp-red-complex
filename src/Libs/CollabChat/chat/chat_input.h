#pragma once
#include "Libs/CollabChat/chat/chat_theme.h"

#include <QString>
#include <QWidget>

#include <memory>

class HighlightLanguage;
class LanguageService;
class PagedTextEditor;
class QResizeEvent;
class GlyphToolButton;

/// Строка ввода сообщения чата.
///
/// Ввод — многострочный редактор markdown, который начинает с одной строки и
/// растёт по мере набора. Enter отправляет, Shift+Enter и Ctrl+Enter переносят
/// на новую строку. Слева от редактора — кнопка с меню, ведущим вверх: через
/// неё сообщение уходит в отдельный документ `text-editor`, где удобно писать
/// длинный текст.
///
/// Виджет не отправляет сообщения сам: он публикует `submitRequested`, а
/// решение принимает потребитель — у библиотеки нет ни сети, ни хранилища.
class ChatInput : public QWidget {
	Q_OBJECT

public:
	explicit ChatInput(QWidget* parent = nullptr);
	~ChatInput() override;

	/// Текст ввода как есть (markdown).
	QString text() const;
	void setText(const QString& text);
	void clear();

	void setPlaceholderText(const QString& text);

	/// Текст заблокирован: например, соединение потеряно.
	void setReadOnly(bool readOnly);
	bool isReadOnly() const;

	void setTheme(const ChatTheme& theme);

	/// Подключить сервис подсветки, чтобы markdown в поле ввода
	/// подсвечивался так же, как в остальных редакторах.
	void setLanguageService(const LanguageService* service);

	/// Минимальное и максимальное число строк, до которого растёт поле.
	void setLinesPerHeight(int minLines, int maxLines);

	/// Текущая высота поля ввода (для внешней раскладки).
	int preferredHeight() const;

signals:
	/// Enter нажат: текст готов к отправке.
	void submitRequested(const QString& text);
	/// Пользователь выбрал «редактировать во внешнем документе».
	void editRequested(const QString& text);
	/// Поле растянулось или сжалось — родителю нужно пересчитать раскладку.
	void heightChanged(int height);

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	void openMenu();
	void applyHeight();

	class Private;
	std::unique_ptr<Private> d;
};
