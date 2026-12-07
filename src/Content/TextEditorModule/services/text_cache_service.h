#pragma once
#include "Libs/Engine/scripting/i_text_buffer_storage.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

class CommandContext;
class DatabasesService;

/// Состояние одной открытой текстовой сессии (документа редактора) в кеше.
///
/// Сессия — это всё, что нужно, чтобы восстановить редактор после перезапуска
/// приложения: путь и кодировка файла, заголовок, признак несохранённых
/// правок, состояние страничной модели (`PagedDocumentBuffer::exportState`),
/// история отмены и повтора (`PagedEditHistory::exportState`), курсоры и
/// прокрутка.
struct TextCacheSession {
	QString id;
	QString path;
	QString encoding = QStringLiteral("UTF-8");
	QString title;
	bool modified = false;
	QByteArray bufferState;
	QByteArray historyState;
	/// Дополнительные курсоры многокурсорного режима (формат — на стороне
	/// документа; сервис хранит байты как есть).
	QByteArray extraCursors;
	int cursorLine = 0;
	int cursorColumn = 0;
	int anchorLine = 0;
	int anchorColumn = 0;
	int scroll = 0;
};

/// Кеш текстовых редакторов в базе данных.
///
/// Одна база типа `text_editor` обслуживает все открытые файлы: разделение
/// идёт по `session_id`, а не по отдельной базе на файл. В базе две таблицы:
/// - `spill` — выгруженные страницы модели (кеш несохранённого текста);
/// - `sessions` — состояние сессии для автовосстановления после перезапуска,
///   включая историю отмены и повтора.
///
/// Сервис реализует `ITextBufferStorage`: `CommandContext::setBuffer`
/// спрашивает у него, куда подставлять выгруженные страницы, поэтому
/// UI-интеграция не нужна — редакторы работают с буфером контекста как раньше.
///
/// Если база недоступна (тип не объявлен, профиль не открылся), сервис
/// откатывается к временному файлу: `defaultBufferStorage()` возвращает
/// `temp`, `createSpillStore()` — пустой указатель.
class TextCacheService : public QObject, public ITextBufferStorage {
	Q_OBJECT
public:
	TextCacheService(DatabasesService* databases,
		std::shared_ptr<CommandContext> globalContext,
		QObject* parent = nullptr);
	~TextCacheService() override;

	// ------------------------------------------------- ITextBufferStorage
	QString defaultBufferStorage() const override;
	bool isDatabaseAvailable() const override;
	std::shared_ptr<IPagedSpillStore> createSpillStore(
		const QString& sessionId) override;
	void releaseSpillStore(const QString& sessionId) override;

	// ---------------------------------------------------------- сессии
	/// Сохранить (добавить или обновить) состояние сессии.
	bool saveSession(const TextCacheSession& session, QString* error = nullptr);
	/// Загрузить состояние сессии; nullopt — сессии нет или база недоступна.
	std::optional<TextCacheSession> loadSession(const QString& id,
		QString* error = nullptr);
	/// Идентификаторы сохранённых сессий: сначала недавно обновлённые.
	QStringList sessionIds() const;
	/// Удалить сессию вместе с её выгруженными страницами.
	bool removeSession(const QString& id);
	/// Удалить все сессии и все записи подкачки (для тестов и сброса кеша).
	void clearSessions();

	/// Последняя ошибка базы (диагностика).
	QString lastError() const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
