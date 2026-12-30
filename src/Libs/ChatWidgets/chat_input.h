#pragma once
#include "Libs/ChatWidgets/chat_features.h"
#include "Libs/ChatWidgets/chat_theme.h"

#include <QImage>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>
#include <memory>

class HighlightLanguage;
class LanguageService;
class PagedTextEditor;
class QMimeData;
class QResizeEvent;

/// Стикер для пикера строки ввода (данные и превью готовит потребитель).
struct ChatStickerChoice {
	QString name;
	/// Markdown-токен для вставки в текст, например `:pack/name:`.
	QString token;
	QString emoji;
	QPixmap preview;
};

/// Стикер-пак для пикера строки ввода.
struct ChatStickerPackChoice {
	QString id;
	QString name;
	QString title;
	QVector<ChatStickerChoice> stickers;
};

/// Строка ввода сообщения чата.
///
/// Ввод — многострочный редактор markdown, который начинает с одной строки и
/// растёт по мере набора. Enter отправляет, Shift+Enter и Ctrl+Enter переносят
/// на новую строку. Слева — кнопка меню «＋» (изображение, видео, редактирование,
/// вставка) и кнопка эмодзи/стикеров; справа — кнопка отправки.
///
/// Виджет не знает ни сети, ни баз данных: импорт файла или картинки буфера в
/// медиа-хранилище делает внешний обработчик, который возвращает готовую строку
/// markdown со ссылкой `media:<sha256>` (не путь к локальному файлу). Без
/// обработчика используется локальная ссылка на путь файла.
///
/// Файлы и картинки не попадают в текст черновика: они добавляются карточками в
/// область вложений над полем ввода, откуда каждый вложенный элемент можно
/// удалить. При отправке markdown вложений присоединяется к тексту сообщения.
class ChatInput : public QWidget {
	Q_OBJECT

public:
	/// Возвращает markdown-блок вложения (`![alt](media:...)`, `!video[...]` или
	/// `!file[имя](media:...)`) для файла либо пустую строку с ошибкой.
	using FileMediaHandler = std::function<QString(const QString& filePath,
		QString* error)>;
	/// Возвращает markdown-блок для картинки из буфера или пусто с ошибкой.
	using ClipboardImageHandler = std::function<QString(const QImage& image,
		QString* error)>;
	using StickerPacksLoader = std::function<QVector<ChatStickerPackChoice>()>;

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

	void setMediaHandlers(FileMediaHandler fileHandler,
		ClipboardImageHandler imageHandler);
	void setStickerPacksLoader(StickerPacksLoader loader);

	/// Возможности UI чата: по умолчанию включены все (desktop).
	void setFeatures(const ChatFeatures& features);
	ChatFeatures features() const;

	/// Импортировать произвольный файл (в том числе картинку или видео) и
	/// добавить его в область вложений над строкой ввода.
	bool insertFileMedia(const QString& filePath);
	/// Добавить все переданные файлы вложениями и вернуть число добавленных.
	int addFileAttachments(const QStringList& filePaths);
	/// Добавить готовый markdown-блок вложения в область над строкой ввода.
	void insertMediaMarkdown(const QString& snippet);
	/// Удалить одно вложение из области над строкой ввода.
	bool removeAttachment(quint64 attachmentId);
	int attachmentCount() const;
	QStringList attachmentFileNames() const;

	/// Единая вставка из буфера обмена: картинка или локальные файлы → вложения,
	/// иначе обычный текст редактора.
	bool pasteFromClipboard();
	bool canPasteFromClipboard() const;

	/// Открыть всплывающий пикер эмодзи и стикер-паков.
	void openEmojiStickerPicker();
	/// Показать контекстное меню редактора (включая «Вставить» с картинкой).
	void showContextMenu(const QPoint& globalPos);

	/// Поддерживает ли строка ввода перетаскиваемые данные (файлы или картинка).
	bool canDropMedia(const QMimeData* mime) const;
	/// Обработать перетаскивание файлов или картинки из DnD во вложения.
	bool dropMedia(const QMimeData* mime);

signals:
	/// Enter или кнопка отправки: текст и markdown отложенных вложений готовы.
	void submitRequested(const QString& text);
	void attachmentsChanged();
	/// Пользователь выбрал «редактировать во внешнем документе».
	void editRequested(const QString& text);
	/// Поле растянулось или сжалось — родителю нужно пересчитать раскладку.
	void heightChanged(int height);
	/// Пользователь попросил открыть управление стикер-паками.
	/// Пользователь выбрал стикер в пикере: стикер отправляется сразу отдельным
	/// сообщением и НЕ вставляется в строку ввода.
	void stickerSendRequested(const QString& token);
	void manageStickerPacksRequested();
	/// Ошибка импорта или вставки медиа (размер, формат, доступность БД).
	void mediaError(const QString& message);

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	void openMenu();
	void applyHeight();

	class Private;
	std::unique_ptr<Private> d;
};
