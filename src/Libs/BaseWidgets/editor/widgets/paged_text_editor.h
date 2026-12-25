#pragma once
#include "Libs/BaseWidgets/extensions/text_edit_extensions.h"
#include "Libs/DataStream/paged_text/i_paged_text_buffer.h"
#include "Libs/DataStream/paged_text/paged_search.h"

#include <QAbstractScrollArea>
#include <QByteArray>
#include <QList>
#include <QMargins>
#include <QPair>
#include <QPoint>
#include <QString>
#include <QVector>

#include <memory>

class QContextMenuEvent;
class QInputMethodEvent;
class QWheelEvent;
class BackgroundTaskRegistry;
class FoldTheme;
class FormatterPlugin;
class FormatterPluginManager;
class HighlightLanguage;
class IPagedSpillStore;
class LanguageService;
class ITextNavigationStrategy;

/// Виртуальный редактор для очень больших файлов.
///
/// В памяти держится только индекс начал строк и несколько страниц текста;
/// остальное читается с диска по мере прокрутки. Функциональные блоки:
/// PagedFileIndexer/PagedDocumentBuffer — файл, страницы и карта изменённых
/// страниц, PagedLineChunks — длинные строки, TextLayout — экранные строки и
/// позиция курсора, PagedTextRenderer — отрисовка, PagedSearch — фоновый
/// поиск, PagedEditHistory — отмена и повтор правок.
///
/// Редактирование устроено так же, как просмотр: правка загружает только
/// затронутые страницы (по 2000 строк) и оставляет их в памяти отдельными
/// буферами — карта «страница → изменённый буфер». Остальные страницы
/// по-прежнему читаются из файла, поэтому память растёт вместе с объёмом
/// правок, а не с размером файла. Объём изменённых страниц ограничен
/// `setMemoryBudget()`; при превышении они выгружаются во временный файл в
/// системном каталоге temp и читаются оттуда по требованию. Редактор можно
/// использовать и без файла (`newDocument()`): тогда всё содержимое живёт
/// в изменённых страницах и при необходимости тоже уходит в файл подкачки.
/// При сохранении изменённые страницы кодируются и записываются, а
/// неизменённые копируются байт в байт, так что переводы строк и BOM
/// исходного файла сохраняются. После записи файл переиндексируется в фоне.
///
/// Многокурсорность: Alt+клик добавляет или убирает курсор (на строке — не
/// больше одного), Shift+Alt мышью или стрелками выделяет прямоугольную
/// область от верхнего курсора, Ctrl+D дублирует строку ниже. Копирование и
/// вырезание без выделения работают со строкой целиком, а вставка
/// распределяет строки буфера по курсорам.
class PagedTextEditor : public QAbstractScrollArea, public IPagedTextBufferObserver {
	Q_OBJECT
public:
	explicit PagedTextEditor(QWidget* parent = nullptr);
	~PagedTextEditor() override;

	/// Подключить общий буфер, предоставленный документом.
	///
	/// Редактор не знает, откуда буфер пришёл: он работает только с
	/// интерфейсом IPagedTextBuffer. Если буфер уже занят писателем,
	/// редактор подключается в режиме только чтения; освободившийся доступ
	/// можно запросить методом requestBufferWriteAccess().
	/// Возвращает false для пустого буфера.
	bool attachBuffer(const std::shared_ptr<IPagedTextBuffer>& buffer,
		bool requestWriteAccess = true);
	/// Отключиться от общего буфера и вернуться к собственному.
	///
	/// `keepHistory` — сохранить историю правок: используется после
	/// сохранения общего буфера в файл, когда редактор продолжает работу
	/// с тем же файлом уже собственным буфером (см. `detachBufferToFile()`).
	void detachBuffer(bool keepHistory = false);
	/// Отключиться от общего буфера и открыть записанный файл собственным
	/// буфером, сохранив историю правок.
	void detachBufferToFile(const QString& path, const QString& encoding);
	bool hasAttachedBuffer() const;
	/// true — редактор владеет эксклюзивным доступом писателя либо работает
	/// с собственным буфером (без общего).
	bool hasBufferWriteAccess() const;
	/// Запросить эксклюзивный доступ писателя у общего буфера.
	/// false — буфер занят другим писателем.
	bool requestBufferWriteAccess();
	/// Отдать эксклюзивный доступ, не отключаясь от буфера.
	bool releaseBufferWriteAccess();
	/// Скопировать текущее содержимое в другой общий буфер («сохранить в
	/// другой буфер»). Запрашивает доступ писателя у получателя.
	bool copyToBuffer(IPagedTextBuffer& target);

	/// IPagedTextBufferObserver: общий буфер изменился извне.
	void pagedTextBufferChanged() override;
	/// IPagedTextBufferObserver: права писателя изменились.
	void pagedTextBufferAccessChanged() override;

	/// Открыть файл. Индексация строк идёт в фоновом потоке.
	/// Подключает собственный буфер: общий буфер отключается.
	/// Поддерживаются UTF-8 и однобайтовые кодировки (QTextCodec);
	/// UTF-16/UTF-32 в прототипе не поддерживаются.
	void openFile(const QString& path, const QString& encoding = QStringLiteral("UTF-8"));
	/// Открыть файл, сохранив историю правок.
	///
	/// Нужно сохранению: файл переиндексируется, но правки пользователя
	/// должны оставаться отменяемыми. Снимки истории к этому моменту уже
	/// содержат явный текст (см. `Private::materializeHistory()`).
	void openFile(const QString& path, const QString& encoding, bool keepHistory);
	void closeFile();
	/// Пустой документ без файла (кнопка «Новый файл»).
	void newDocument();

	QString filePath() const;
	bool isIndexing() const;
	int lineCount() const;
	/// Длина самой длинной строки (в байтах; для UTF-8/ASCII совпадает
	/// с числом символов). Считается при индексации; после правок — верхняя
	/// оценка, которая не уменьшается.
	int maxLineLength() const;

	int firstVisibleLine() const;
	/// Текст строки (читается из страницы; для тестов и копирования).
	QString lineText(int line) const;

	/// Высота всего содержимого при заданной ширине с учётом переноса строк.
	///
	/// Нужна встроенным редакторам без собственной прокрутки: строка ввода
	/// чата растёт вместе с текстом, а блок кода занимает всю свою высоту.
	int contentHeightForWidth(int width) const;

	/// Заменить всё содержимое документа.
	///
	/// Годится и для встроенного редактора, которому документ не открывали:
	/// пустой документ создаётся сам (как кнопкой «Новый файл»). После
	/// замены история правок начинается заново, а содержимое становится
	/// точкой отсчёта для отмены. false — содержимое принадлежит общему
	/// буферу, занятому другим писателем.
	bool setText(const QString& text);
	/// Всё содержимое одной строкой; строки разделены '\n'.
	QString text() const;
	/// Подсказка, которая рисуется в пустом документе (без файла и без
	/// введённого текста). Пустая строка — подсказки нет.
	void setPlaceholderText(const QString& text);
	QString placeholderText() const;
	/// Выбрать язык подсветки по mime-типу содержимого (`text/html`,
	/// `application/json; charset=utf-8`). false — язык не распознан или
	/// сервис подсветки не подключён.
	bool setContentType(const QString& contentType);
	/// Mime-тип текущего языка подсветки; пустой — редактор не может его отдать.
	QString contentType() const;

	/// Позиция курсора: строка и колонка (в символах, с нуля).
	int cursorLine() const;
	int cursorColumn() const;
	/// Есть ли выделение (сравниваются позиции, текст не собирается).
	bool hasSelection() const;
	/// Номер экранной строки внутри логической (с учётом WordWrap).
	int cursorVisualRow() const;
	bool isCursorVisible() const;
	/// Отображаемая часть строки (с учётом кусочной загрузки).
	QString displayedLineText(int line) const;
	void setCursorPosition(int line, int column, bool keepAnchor = false);
	void selectAll();
	/// Выделенный текст (многострочный — через '\n').
	QString selectedText() const;

	/// Число курсоров (в обычном режиме — 1).
	int cursorCount() const;
	/// Позиции всех курсоров в текстовом порядке: QPoint(строка, колонка).
	QList<QPoint> cursorPositions() const;
	/// Добавить курсор в позицию. На одной строке — только один курсор;
	/// если на строке уже есть курсор, вызов ничего не меняет.
	void addCursorAt(int line, int column);
	/// Убрать дополнительные курсоры, оставив основной.
	void clearExtraCursors();

	/// Кодировка, которой открыт файл.
	QString encoding() const;
	/// Сменить кодировку документа.
	///
	/// Документ с файлом без правок перечитывается в новой кодировке
	/// целиком. У несохранённого документа (нет файла или есть правки)
	/// меняется кодировка модели: неизменённые страницы читаются из файла
	/// заново уже в новой кодировке, а правки остаются текстом в памяти и
	/// будут записаны новой кодировкой при сохранении. Набранный текст при
	/// этом не искажается. false — общий буфер (его кодировка принадлежит
	/// источнику) или кодировка не изменилась.
	bool setEncoding(const QString& encoding);

	/// Режим «только чтение»: правки запрещены, навигация и копирование
	/// работают как обычно.
	bool isReadOnly() const;
	void setReadOnly(bool readOnly);

	/// Заморозка: «только чтение», которое не меняет ни масштаб, ни
	/// прокрутку.
	///
	/// Колесо мыши не увеличивает шрифт (в отличие от обычного `Ctrl+колесо`)
	/// и не прокручивает текст: событие остаётся необработанным, и жест
	/// уходит владельцу — прокручивается то, во что редактор вложен (лента,
	/// карточка). `setFontSize` при `frozen` ничего не делает: размер шрифта
	/// зафиксирован тем, с которым редактор заморозили; клавиши не двигают
	/// курсор. Так показывается код в карточке ленты: блок не «уезжает» под
	/// курсором и не ломает раскладку.
	///
	/// Мышь заморозка сама по себе не отключает: этим управляют
	/// `setMouseSelectionEnabled` и `setSelectionAutoScrollEnabled`.
	bool isFrozen() const;
	void setFrozen(bool frozen);

	/// Ставить ли курсор и выделять текст мышью (щелчок, двойной щелчок,
	/// протяжка). Включено по умолчанию.
	///
	/// Выключение не мешает выделению извне: владелец (карточка ленты) может
	/// задать диапазон через `setSelectionOffsets` и скопировать его.
	bool isMouseSelectionEnabled() const;
	void setMouseSelectionEnabled(bool enabled);
	/// Прокручивать ли текст, когда выделение тянут за край области.
	/// Включено по умолчанию.
	///
	/// Автопрокрутка нужна обычному редактору, но вредна встроенному: у него
	/// нет своей полосы прокрутки, а прокручивается вложивший его виджет —
	/// текст «уезжал» бы под курсором, пока жест ведёт карточка.
	bool isSelectionAutoScrollEnabled() const;
	void setSelectionAutoScrollEnabled(bool enabled);

	/// Позиция в `text()` под точкой в координатах области просмотра
	/// (`viewport()`) — для выделения, которым владеет внешний виджет.
	int offsetAt(const QPoint& point) const;
	/// Выделить диапазон `text()`; `from >= to` снимает выделение.
	///
	/// В отличие от `setCursorPosition`, не прокручивает вид: встроенный
	/// редактор не должен сдвигаться под рукой владельца. Курсор остаётся в
	/// конце диапазона, но каретка рисуется только при фокусе — карточка
	/// ленты выделяет код, не забирая фокус у себя.
	void setSelectionOffsets(int from, int to);

	/// Есть ли несохранённые изменения (изменённые страницы в памяти).
	bool isModified() const;

	/// Состояние страничной модели и истории отмены для кеша/восстановления.
	/// Модель несёт только изменённые страницы, история — снимки правок.
	QByteArray exportBufferState() const;
	QByteArray exportHistoryState() const;
	/// Восстановить содержимое и историю из кеша (после открытия файла или
	/// для документа без файла). Курсор и прокрутку выставляет вызывающая
	/// сторона. false — состояние повреждено.
	bool restoreCachedState(const QByteArray& bufferState,
		const QByteArray& historyState, QString* error = nullptr);
	/// Зафиксировать текущее содержимое как сохранённое без записи файла:
	/// следующие правки снова дают modified. Нужен документам, которые
	/// держат текст в контексте (`data`) или в общем буфере, а не в файле.
	void markContentSaved();
	/// Сколько страниц изменено в памяти — карта «страница → буфер».
	int modifiedPageCount() const;

	/// Предел памяти под изменённые страницы (байт); 0 — без предела.
	/// Когда предел превышен, изменённые страницы выгружаются во временный
	/// файл в системном каталоге temp и читаются оттуда при необходимости.
	void setMemoryBudget(qint64 bytes);
	qint64 memoryBudget() const;
	/// Сколько памяти занимают изменённые страницы сейчас.
	qint64 bufferedBytes() const;
	/// Сколько изменённых страниц имеет запись во временном файле.
	int spilledPageCount() const;
	/// Путь временного файла подкачки; пустая строка — файл ещё не создан.
	QString spillFilePath() const;
	/// Подменить хранилище выгруженных страниц (например, базой данных).
	/// Пустой указатель возвращает временный файл.
	void setSpillStore(const std::shared_ptr<IPagedSpillStore>& store);

	/// Записать изменения в текущий файл. false — файла нет или ошибка
	/// записи (подробности в сигнале saved()).
	bool save();
	/// Записать изменения в указанный файл; работа продолжается с ним.
	bool saveAs(const QString& path);

	bool canUndo() const;
	bool canRedo() const;
	bool undo();
	bool redo();

	/// Вставить текст в позицию курсора (заменяет выделение).
	bool insertText(const QString& text);
	/// Удалить выделение, а при его отсутствии — символ справа.
	bool deleteSelection();
	void copy();
	void cut();
	void paste();

	void setLanguageService(const LanguageService* service);
	void setFormatterManager(FormatterPluginManager* manager);
	/// Реестр фоновых задач приложения (индексация, поиск, форматирование).
	///
	/// Приходит от документа, который берёт его из своего контекста
	/// (`CommandController::backgroundTasks()`). nullptr — задачи не
	/// регистрируются, поведение редактора не меняется.
	void setBackgroundTaskRegistry(BackgroundTaskRegistry* registry);
	/// Включить подсветку по языку; nullptr — без подсветки.
	bool setHighlightingLanguage(const HighlightLanguage* language);
	const HighlightLanguage* highlightingLanguage() const;
	bool isHighlightingEnabled() const;
	void setHighlightingEnabled(bool enabled);

	/// Доступен ли форматировщик для выбранного языка.
	bool canFormat() const;
	bool isFormatting() const;
	/// Форматирование всего документа.
	///
	/// Сохранённый документ без правок перезаписывается на месте. Если
	/// документа нет на диске (нет пути) или в нём есть несохранённые
	/// правки, содержимое выгружается во временный файл, форматируется и
	/// возвращается в память; исходный файл при этом не меняется.
	bool formatDocument();
	qint64 fileSize() const;

	int fontSize() const;
	void setFontSize(int size);
	bool wordWrap() const;
	void setWordWrap(bool enabled);
	bool lineNumbersVisible() const;
	void setLineNumbersVisible(bool visible);

	/// Режим чтения: поле вокруг текста и максимальная ширина колонки.
	///
	/// Пустые отступы и `maxWidth <= 0` — обычный редактор во всю ширину.
	/// Как в просмотре узлов SystemRouter: содержимое отступает от краёв,
	/// а при широком окне колонка центрируется и не растягивается.
	QMargins contentMargins() const;
	void setContentMargins(const QMargins& margins);
	int contentMaxWidth() const;
	void setContentMaxWidth(int width);

	/// Подсвечивать строки, на которых стоят курсоры. По умолчанию включено.
	/// Подсветка — фон строки во всю ширину области текста; каретка рисуется
	/// поверх неё.
	bool isCursorLineHighlightEnabled() const;
	void setCursorLineHighlightEnabled(bool enabled);

	/// Ширина отступа и табуляции в символах.
	int tabWidth() const;
	void setTabWidth(int spaces);
	/// Что вставляет Tab: пробелы или '\t'.
	Extensions::TextEdit::TabMode tabMode() const;
	void setTabMode(Extensions::TextEdit::TabMode mode);
	/// Как записывать ведущие табы при сохранении.
	Extensions::TextEdit::TabMode saveTabMode() const;
	void setSaveTabMode(Extensions::TextEdit::TabMode mode);

	/// Стратегия Ctrl+Left/Right; nullptr — встроенная стратегия по словам.
	const ITextNavigationStrategy* navigationStrategy() const;
	void setNavigationStrategy(const ITextNavigationStrategy* strategy);

	/// Поиск по строкам: счётчик считается в фоне, подсвечиваются
	/// только видимые вхождения.
	void setSearchQuery(const QString& query);
	QString searchQuery() const;
	int searchMatchCount() const;
	int currentSearchIndex() const;
	/// Фоновая задача поиска ещё выполняется.
	bool isSearching() const;
	void searchNext();
	void searchPrevious();
	void setSearchCaseSensitive(bool enabled);
	bool searchCaseSensitive() const;

	/// Сворачивать многострочные блоки `start`/`end` из правил языка.
	/// Слева от блока рисуются кнопки: меню блока и сворачивание; у
	/// свёрнутого блока остаётся одна кнопка «развернуть».
	bool isFoldingEnabled() const;
	void setFoldingEnabled(bool enabled);
	/// Показывать вложенные блоки отдельно. Выключено — остаётся только
	/// внешний диапазон, как в простом режиме.
	bool isNestedFoldingEnabled() const;
	void setNestedFoldingEnabled(bool enabled);
	/// Сворачивать блоки встроенных языков (CSS/JS внутри HTML).
	bool isEmbeddedFoldingEnabled() const;
	void setEmbeddedFoldingEnabled(bool enabled);
	/// Подсвечивать весь блок, в котором стоит единственный курсор.
	bool isBlockHighlightEnabled() const;
	void setBlockHighlightEnabled(bool enabled);
	/// Цвета блоков и кнопок сворачивания из темы.
	void setFoldTheme(const FoldTheme& theme);
	/// Найденные блоки `start`/`end` (начальная и конечная строки, включительно).
	QVector<QPair<int, int>> foldableBlocks() const;
	/// Язык содержимого блока (`css`, `javascript`); пусто — язык документа.
	QString blockLanguage(int startLine) const;
	/// Свернуть/развернуть блок, начинающийся на строке. false — блока нет.
	/// anchorBottom — сворачивание кнопкой на закрывающем блоке: нижняя
	/// часть текста остаётся на месте, а верхняя приезжает к курсору.
	bool toggleFold(int startLine, bool anchorBottom = false);
	/// Развернуть все свёрнутые блоки, не сдвигая видимую область.
	bool unfoldAll();

	/// Все совпадения текущего поиска (для диалога замены). Ссылка живёт до
	/// следующего поиска/правки; копировать многотысячный список не нужно.
	const QVector<PagedSearchMatch>& searchMatches() const;
	/// Перейти к совпадению и выделить его.
	bool activateSearchMatch(int index);
	/// Заменить одно совпадение текущего поиска; после правки поиск
	/// перезапускается сам.
	bool replaceSearchMatch(int index, const QString& replacement);
	/// Заменить все совпадения текущего поиска. Замены идут от конца к
	/// началу, поэтому координаты ещё не заменённых совпадений не сдвигаются.
	/// Возвращает число выполненных замен.
	int replaceAllSearchMatches(const QString& query, const QString& replacement);

signals:
	/// Индексация завершилась; false — файл не открыт или кодировка не та.
	void indexingFinished(bool success, const QString& errorMessage);
	void lineCountChanged(int lines);
	void cursorPositionChanged(int line, int column);
	/// Содержимое изменилось правкой пользователя или отменой/повтором.
	/// Программная замена (`setText`) сигнал не отправляет.
	void contentChanged();
	void searchCountChanged(int matches);
	/// Нажато Ctrl+F: документ показывает панель поиска и передаёт ей фокус.
	void findRequested();
	/// Включение/выключение сворачивания блоков текста.
	void foldingEnabledChanged(bool enabled);
	/// Из меню блока: открыть блок в другом редакторе. includeMarkers —
	/// включить строки `start` и `end` в новый документ.
	void openBlockRequested(int startLine, int endLine, bool includeMarkers);
	/// Промежуточное количество найденных совпадений во время фонового поиска.
	void searchProgressChanged(int matches);
	void searchCurrentChanged(int current, int total);
	void fontSizeChanged(int size);
	void wordWrapChanged(bool enabled);
	void lineNumbersVisibleChanged(bool visible);
	void cursorLineHighlightEnabledChanged(bool enabled);
	void highlightingChanged();
	void highlightingEnabledChanged(bool enabled);
	void formattingStarted();
	void formattingFinished(bool changed);
	void formattingFailed(const QString& errorMessage);
	/// Изменилось наличие несохранённых правок.
	void modifiedChanged(bool modified);
	void undoAvailableChanged(bool available);
	void redoAvailableChanged(bool available);
	/// Изменённые страницы выгружены во временный файл (pages — сколько
	/// страниц сейчас лежит в файле подкачки; 0 — файла нет).
	void bufferSpilled(int pages);
	/// Файл записан; success=false — текст ошибки в errorMessage.
	void saved(const QString& path, bool success, const QString& errorMessage);
	/// Изменился эксклюзивный доступ к общему буферу (true — редактор пишет).
	void bufferWriteAccessChanged(bool writable);

protected:
	bool event(QEvent* event) override;
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void scrollContentsBy(int dx, int dy) override;
	void keyPressEvent(QKeyEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void leaveEvent(QEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	void inputMethodEvent(QInputMethodEvent* event) override;
	void contextMenuEvent(QContextMenuEvent* event) override;

private:
	void updateViewportMargins();
	/// Меню блока: открыть блок в другом редакторе с маркерами или без них.
	void showBlockMenu(int startLine, int endLine);

	struct Private;
	std::unique_ptr<Private> d;
};
