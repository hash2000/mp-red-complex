#pragma once
#include "Libs/Feed/feed/feed_types.h"

#include <QObject>
#include <QString>
#include <QVector>

#include <memory>
#include <optional>

namespace Feed {

class IFeedStorage;

/// Модель истории ленты.
///
/// Держит загруженную часть истории (не больше `maxDepth` записей), подгружает
/// её страницами от новых к старым и сообщает представлению о каждом
/// изменении. Модель не знает ни о виджетах, ни о сети: хранилище
/// подставляется снаружи, поэтому одна и та же модель работает с журналом
/// реплики, базой сервиса и памятью теста.
///
/// Порядок в модели — от старых к новым: так удобнее и представлению, которое
/// рисует ленту снизу вверх, и ограничению глубины (отбрасываются первые).
class Model : public QObject {
	Q_OBJECT

public:
	explicit Model(QObject* parent = nullptr);
	~Model() override;

	/// Подключить хранилище. Модель забирает историю из него при `reload()`.
	void setStorage(std::unique_ptr<IFeedStorage> storage);
	IFeedStorage* storage() const;

	void setOptions(const Options& options);
	const Options& options() const;

	/// Перечитать историю с конца: самая свежая страница записей.
	void reload();
	/// Подгрузить более старые записи (прокрутка вглубь истории).
	/// false — история закончилась или загрузка уже идёт.
	bool loadOlder();
	/// Загрузить всё, что помещается в ограничение глубины.
	void loadAll();

	/// Записи от старых к новым.
	const QVector<Entry>& entries() const;
	int count() const;
	bool isEmpty() const;

	/// Есть ли ещё не загруженные записи вглубь истории.
	bool hasOlder() const;
	/// Идёт ли загрузка страницы.
	bool isLoading() const;

	/// Есть ли такая запись в загруженной истории.
	bool contains(const QString& id) const;

	/// Добавить запись в конец (пришло от сети или добавлено нами).
	/// Возвращает false, если такая запись уже есть.
	bool append(const Entry& entry);
	/// Заменить данные существующей записи с тем же id (порядок сохраняется).
	bool update(const Entry& entry);
	/// Удалить запись по идентификатору.
	bool remove(const QString& id);

	/// Ограничение глубины: лишние старые записи отбрасываются.
	void trimToDepth();

signals:
	/// История перечитана целиком: представлению нужно пересобрать ленту.
	void reset();
	/// В начало добавлена пачка старых записей.
	void olderLoaded(int addedCount);
	/// В конец добавлена запись.
	void appended(const Entry& entry);
	/// Изменена существующая запись.
	void updated(const QString& id);
	/// Запись удалена из модели.
	void removed(const QString& id);
	/// Старые записи отброшены ограничением глубины.
	void trimmed(int removedCount);
	void loadingChanged(bool loading);
	/// Состояние истории: ошибки и загрузка.
	void statusMessage(const QString& message, bool error);

private:
	class Private;
	std::unique_ptr<Private> d;
};

} // namespace Feed
