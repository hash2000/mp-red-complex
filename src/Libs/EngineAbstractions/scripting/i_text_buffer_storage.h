#pragma once
#include "Libs/DataStream/paged_text/i_paged_spill_store.h"

#include <QString>

#include <memory>

/// Доступ к хранилищу буферов контекста (кеш текстовых редакторов).
///
/// Интерфейс отделяет движок от модуля, который знает, где лежит кеш:
/// `CommandContext::setBuffer` спрашивает у сервиса, куда подставлять
/// выгруженные страницы, и не зависит от `TextEditorModule`.
///
/// Реализация по умолчанию — `TextCacheService` (`Content/TextEditorModule`):
/// одна база типа `text_editor` на все открытые файлы (таблицы `spill` и
/// `sessions`).
class ITextBufferStorage {
public:
	virtual ~ITextBufferStorage() = default;

	/// Предпочтительное хранилище подкачки: `database` или `temp`.
	///
	/// Значение берётся из конфигурации модуля
	/// (`database.types.text_editor.buffer.storage`) и понижается до `temp`,
	/// если база недоступна.
	virtual QString defaultBufferStorage() const = 0;

	/// Доступна ли база кеша (тип объявлен, файл открывается, миграции
	/// применены). false — остаётся временный файл.
	virtual bool isDatabaseAvailable() const = 0;

	/// Хранилище выгруженных страниц для сессии (обычно
	/// `namespace контекста + "." + имя буфера`). Одна база обслуживает все
	/// сессии; данные разделяются по `sessionId`.
	virtual std::shared_ptr<IPagedSpillStore> createSpillStore(
		const QString& sessionId) = 0;

	/// Освободить данные сессии в хранилище (закрытие буфера): записи
	/// подкачки удаляются, состояние сессии остаётся до `removeSession`.
	virtual void releaseSpillStore(const QString& sessionId) = 0;
};
