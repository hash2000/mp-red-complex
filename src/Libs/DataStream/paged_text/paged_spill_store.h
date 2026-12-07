#pragma once
#include "Libs/DataStream/paged_text/i_paged_spill_store.h"

#include <memory>

/// Хранилище выгруженных страниц во временном файле.
///
/// Реализация по умолчанию для `PagedDocumentBuffer`: файл создаётся в
/// системном каталоге (`QDir::tempPath()`) и удаляется при уничтожении
/// хранилища (`QTemporaryFile` с `setAutoRemove(true)` — стандартный механизм
/// Qt, не зависящий от ОС). Если приложение аварийно завершится, файл останется
/// в системном каталоге временных файлов и будет убран штатной очисткой ОС.
///
/// Запись идёт в открытый `QTemporaryFile`, чтение — отдельным `QFile` по
/// пути: так копия модели для фонового поиска может читать страницы, пока
/// редактор дописывает новые записи (файл только растёт).
///
/// Данные лежат в открытом виде, как и в самом документе, поэтому файл
/// создаётся только при реальном превышении предела памяти.
class PagedSpillStore : public IPagedSpillStore {
public:
	PagedSpillStore();
	~PagedSpillStore() override;

	bool isValid() const override;
	QString description() const override;
	bool write(const QStringList& lines, qint64& token) override;
	bool read(qint64 token, QStringList& lines) const override;
	void clear() override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
