#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

class IPagedSpillStore;

/// Снимок одной страницы для истории правок.
///
/// Чистая страница не хранит текст: он читается из файла, поэтому в снимке
/// достаточно признака `dirty == false`. Именно это делает отмену больших
/// правок дешёвой: страницы, которые до правки были чистыми, при отмене
/// снова становятся «читай из файла».
struct PagedPageSnapshot {
	QStringList lines;
	QString newline;
	bool loaded = false;
	bool dirty = false;
};

/// Виртуальная модель текста виртуального редактора.
///
/// Файл не читается целиком: `PagedFileIndexer` отдаёт смещения начал строк,
/// страницы по 2000 строк загружаются по требованию, а изменённые страницы
/// остаются в памяти отдельными буферами — это и есть карта «страница →
/// изменённый буфер». Неизменённые страницы по-прежнему читаются с диска,
/// поэтому память растёт вместе с объёмом правок, а не с размером файла.
///
/// Объём изменённых страниц ограничен `memoryBudget()`. Когда предел
/// превышен, страницы выгружаются в хранилище (`IPagedSpillStore`): по
/// умолчанию это временный файл (`PagedSpillStore`), но вызывающая сторона
/// может подставить базу данных — тогда кеш переживает перезапуск
/// приложения. Такой файл нужен и документу без файла: его содержимое
/// целиком живёт в изменённых страницах.
class PagedDocumentBuffer {
public:
	/// Сколько исходных строк файла покрывает одна страница.
	static constexpr int kPageLines = 2000;
	/// Предел памяти под изменённые страницы по умолчанию (32 МиБ).
	static constexpr qint64 kDefaultMemoryBudget = 32 * 1024 * 1024;

	void reset(const QString& filePath, const QByteArray& encodingName,
		const QVector<qint64>& starts, qint64 size, int baseMaxLineLength = 0);
	/// Пустой документ без файла: одна пустая строка.
	void resetEmpty(const QByteArray& encodingName);
	void clear();

	bool isValid() const;
	QString path() const;
	QByteArray encodingName() const;
	/// Сменить кодировку модели.
	///
	/// Индекс строк построен по байтам файла и от кодировки не зависит,
	/// поэтому загруженные чистые страницы просто декодируются заново при
	/// следующем обращении, а изменённые страницы остаются текстом в памяти
	/// (их закодирует новая кодировка при сохранении). false — кодировка
	/// уже такая.
	bool setEncodingName(const QByteArray& encodingName);
	bool hasFile() const;
	/// Размер исходного файла; 0 для документа без файла.
	qint64 sourceFileSize() const;

	/// Текущее число строк (после правок оно может отличаться от исходного).
	int lineCount() const;
	/// Верхняя оценка самой длинной строки: для исходного файла точная,
	/// после правок не уменьшается (полный пересчёт потребовал бы чтения
	/// всех страниц).
	int maxLineLength() const;
	/// Текст строки; страница подгружается с диска или из файла подкачки.
	QString lineAt(int line) const;

	/// Заменить диапазон текстом `text` (координаты — логическая строка и
	/// колонка в символах). Пустой `text` означает удаление. Возвращает false,
	/// если координаты некорректны или замена ничего не меняет.
	bool replace(int startLine, int startColumn, int endLine, int endColumn,
		const QString& text);

	int pageCount() const;
	/// Страницы, которых касается диапазон логических строк.
	QVector<int> pagesForLines(int startLine, int endLine) const;
	/// Состояние страницы до/после правки (см. PagedPageSnapshot).
	PagedPageSnapshot pageSnapshot(int page) const;
	/// Восстановить состояние страницы (отмена и повтор правки).
	void restorePage(int page, const PagedPageSnapshot& snapshot);

	/// Снимок исходного (файлового) содержимого страницы.
	///
	/// Нужен истории правок перед сохранением: чистая страница в снимке
	/// означает «читать из файла», и после записи файла это вернуло бы уже
	/// сохранённый текст. Читается именно файл, а не текущее состояние
	/// страницы: изменённая страница в памяти содержит текст после правки.
	PagedPageSnapshot originalPageSnapshot(int page) const;

	/// Сколько страниц изменено в памяти (ещё не записано в файл).
	int dirtyPageCount() const;
	bool hasChanges() const;

	/// Предел памяти под изменённые страницы; 0 — без предела.
	void setMemoryBudget(qint64 bytes);
	qint64 memoryBudget() const;
	/// Сколько памяти занимают изменённые страницы сейчас.
	qint64 bufferedBytes() const;
	/// Сколько изменённых страниц имеет запись в хранилище.
	int spilledPageCount() const;
	/// Описание хранилища подкачки (`IPagedSpillStore::description`).
	/// Пустая строка — записей ещё нет.
	QString spillFilePath() const;
	/// Выгрузить изменённые страницы, пока память не уложится в предел.
	void enforceMemoryBudget() const;

	/// Подменить хранилище выгруженных страниц (например, базой данных).
	///
	/// Внешнее хранилище принадлежит вызывающей стороне и переживает
	/// `reset()`/`clear()` модели: правка файла, смена кодировки и загрузка
	/// нового содержимого не должны терять кеш. Пустой указатель возвращает
	/// хранилище по умолчанию (временный файл).
	void setSpillStore(std::shared_ptr<IPagedSpillStore> store);
	/// Хранилище задано извне (сбрасывается только явным setSpillStore).
	bool hasExternalSpillStore() const;

	/// Состояние модели для восстановления без файла: путь, кодировка,
	/// индекс строк, размер файла, перевод строки, BOM, длина строки и
	/// изменённые страницы с текстом. Чистые страницы текста не несут — они
	/// читаются из файла заново.
	///
	/// Формат версионирован. Пустой результат — состояние собрать не удалось
	/// (изменённая страница недоступна ни в памяти, ни в хранилище).
	QByteArray exportState() const;
	/// Восстановить состояние, собранное `exportState()`.
	///
	/// Метод самодостаточен: если состояние содержит индекс строк, структура
	/// страниц пересоздаётся внутри; для документа без файла — `resetEmpty()`
	/// и страницы из состояния. Внешнее хранилище подкачки не меняется.
	/// false — состояние повреждено или несовместимо по версии; в этом случае
	/// модель остаётся в прежнем виде.
	bool importState(const QByteArray& state, QString* error = nullptr);

	/// Записать текущее состояние в файл. Неизменённые страницы копируются
	/// с диска байт в байт, изменённые — кодируются и разделяются тем же
	/// переводом строки, что был в файле. Возвращает false и заполняет
	/// `error` при ошибке записи.
	/// @param lineTransform если задан, каждая строка пропускается через него
	/// перед кодированием (например, замена ведущих табов пробелами);
	/// в этом случае файл переписывается построчно целиком.
	bool saveTo(const QString& targetPath, QString* error,
		const std::function<QString(const QString&)>& lineTransform = {}) const;

	/// Полная копия модели: индекс строк, изменённые страницы, память и
	/// файл подкачки. Строки копируются по значению, поэтому правки копии
	/// не влияют на оригинал. Файл подкачки общий: записи в него только
	/// дописываются, поэтому копия читает те же страницы и не меняет их.
	std::shared_ptr<PagedDocumentBuffer> clone() const;

private:
	struct Page {
		/// Индекс первой исходной строки страницы.
		int originalFirst = 0;
		/// Сколько исходных строк покрывает страница.
		int originalCount = 0;
		/// Текущее число строк страницы (после правок может отличаться).
		int currentCount = 0;
		/// Текущее содержимое; действительно только при `loaded`.
		QStringList lines;
		/// Перевод строки, которым страница разделена в файле.
		QString newline;
		bool loaded = false;
		bool dirty = false;
		/// Идентификатор записи страницы в хранилище подкачки (-1 — нет).
		qint64 spillToken = -1;
		/// Память под строки страницы (учитывается только для изменённых).
		qint64 memoryBytes = 0;
		/// Счётчик обращений для выбора страницы при выгрузке.
		quint64 access = 0;
	};

	int countOf(const Page& page) const;
	void invalidateCounts() const;
	void ensurePrefix() const;
	bool locate(int line, int& page, int& index) const;
	void ensureLoaded(int page) const;
	void loadPage(int page) const;
	/// Прочитать строки страницы из файла-источника (без учёта правок).
	/// Возвращает false, если файла или его части нет.
	bool readOriginalLines(const Page& page, QStringList& lines,
		QString& newline) const;
	void trimLoadedPages() const;
	void markDirty(int page);
	void refreshPageMemory(int page) const;
	void updateMaxLineLength(const QStringList& lines);
	void detectFileFacts(const QString& filePath);
	bool spillPage(int page) const;
	void enforceMemoryBudget(int protectedPage) const;
	/// Сбросить хранилище подкачки, если оно не задано извне.
	void resetSpillStore();
	/// Полная перезапись с преобразованием каждой строки.
	bool saveWithTransform(const QString& targetPath, QString* error,
		const std::function<QString(const QString&)>& lineTransform) const;

	mutable QVector<Page> pages;
	mutable QVector<int> prefix;
	mutable bool prefixDirty = true;
	mutable QList<int> loadedOrder;
	mutable std::shared_ptr<IPagedSpillStore> spillStore;
	/// Хранилище задано вызывающей стороной: `reset()`/`clear()` его не
	/// сбрасывают, иначе кеш базы данных терялся бы при перечитывании файла.
	bool externalSpillStore = false;
	mutable qint64 dirtyMemory = 0;
	mutable quint64 accessCounter = 0;

	QString filePath;
	QByteArray codecName = "UTF-8";
	QVector<qint64> lineStarts;
	qint64 fileSize = 0;
	QString defaultNewline = QStringLiteral("\n");
	bool bom = false;
	int maxLength = 0;
	int dirtyPages = 0;
	int cachePages = 4;
	qint64 budget = kDefaultMemoryBudget;
};
