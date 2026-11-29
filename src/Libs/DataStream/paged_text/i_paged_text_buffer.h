#pragma once
#include <QString>
#include <QtGlobal>

#include <functional>

class PagedDocumentBuffer;

/// Наблюдатель изменений общего текстового буфера.
///
/// Наблюдатели вызываются в потоке того, кто изменил буфер. Редактор,
/// который живёт в другом потоке, сам переносит обновление в свой поток.
class IPagedTextBufferObserver {
public:
	virtual ~IPagedTextBufferObserver() = default;

	/// Содержимое буфера изменилось: выросла revision().
	virtual void pagedTextBufferChanged() = 0;

	/// Изменились права писателя (доступ занят или освобождён).
	/// По умолчанию реакция не требуется.
	virtual void pagedTextBufferAccessChanged() { }
};

/// Общий текстовый буфер для PagedTextEditor.
///
/// Редактор не знает, откуда пришёл буфер — из контекста, от документа или
/// команды: он работает только с этим интерфейсом. Реализация (например,
/// ContextBuffer) хранит PagedDocumentBuffer, ревизию и права доступа.
///
/// Модель доступа — один писатель, много читателей. Писатель получает
/// эксклюзивное право через requestWriteAccess(owner) и удерживает его до
/// releaseWriteAccess(owner); остальные владельцы могут только читать.
/// Как только писатель освободил доступ, его может запросить любой другой
/// редактор или команда.
class IPagedTextBuffer {
public:
	virtual ~IPagedTextBuffer() = default;

	/// Страничная модель для чтения и правки. Редактор-писатель меняет её
	/// напрямую и после правки вызывает notifyChanged().
	virtual PagedDocumentBuffer* document() = 0;
	virtual const PagedDocumentBuffer* document() const = 0;

	virtual QString path() const = 0;
	virtual QString encoding() const = 0;
	virtual qint64 fileSize() const = 0;

	/// Счётчик изменений содержимого: растёт при каждой правке.
	virtual quint64 revision() const = 0;

	/// Сообщить об изменении содержимого: увеличивает ревизию и уведомляет
	/// наблюдателей. Редактор-писатель вызывает его после своих правок;
	/// реализации ContextBuffer делают это сами при правке через свой API.
	virtual void notifyChanged() = 0;

	/// Запросить эксклюзивный доступ писателя. owner — владелец (редактор
	/// или команда), обычно указатель на QObject. true — доступ получен
	/// (в том числе повторно тем же владельцем).
	virtual bool requestWriteAccess(const void* owner) = 0;
	/// Освободить доступ, если он принадлежит owner. true — доступ освобождён.
	virtual bool releaseWriteAccess(const void* owner) = 0;
	virtual bool hasWriteAccess(const void* owner) const = 0;
	virtual bool isWriteAccessFree() const = 0;
	virtual const void* writeAccessOwner() const = 0;

	virtual void addObserver(IPagedTextBufferObserver* observer) = 0;
	virtual void removeObserver(IPagedTextBufferObserver* observer) = 0;

	/// Записать содержимое в файл. lineTransform — необязательное
	/// преобразование каждой строки (например, ведущие табы в пробелы).
	/// Успешная запись сбрасывает изменённые страницы: буфер снова чистый,
	/// а path() указывает на записанный файл.
	virtual bool saveTo(const QString& path, QString* error,
		const std::function<QString(const QString&)>& lineTransform = {}) = 0;
};
