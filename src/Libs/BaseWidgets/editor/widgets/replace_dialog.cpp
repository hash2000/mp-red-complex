#include "Libs/BaseWidgets/editor/widgets/replace_dialog.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

namespace {

/// Сколько символов строки показывать в списке фрагментов.
constexpr int kSnippetLength = 120;

/// Размер страницы списка совпадений. В большом файле поиск может найти
/// сотни тысяч совпадений; создавать по строке и кнопке на каждое — значит
/// повесить GUI. Список листается страницами, «Заменить всё» обрабатывает
/// весь набор.
constexpr int kResultsPageSize = 200;

QString snippetFor(const QString& line, int start) {
	if (line.isEmpty()) {
		return QString();
	}

	// Сначала вырезаем короткий фрагмент: строка в большом файле может быть
	// многомегабайтной, и копировать её целиком ради подсказки нельзя.
	const int lineLength = line.size();
	const int from = lineLength <= kSnippetLength
		? 0 : qBound(0, start - kSnippetLength / 3, lineLength - kSnippetLength);
	const int length = qMin(kSnippetLength, lineLength - from);
	QString text = line.mid(from, length);
	text.replace(QLatin1Char('\t'), QStringLiteral("    "));
	text = text.trimmed();
	return (from > 0 ? QStringLiteral("…") : QString()) + text
		+ (from + length < lineLength ? QStringLiteral("…") : QString());
}

QString matchLabel(int index, const PagedSearchMatch& match, const QString& snippet) {
	return ReplaceDialog::tr("%1  %2:%3  %4")
		.arg(index + 1)
		.arg(match.line + 1)
		.arg(match.start + 1)
		.arg(snippet);
}

} // namespace

class ReplaceDialog::Private {
public:
	ReplaceDialog* q = nullptr;
	PagedTextEditor* editor = nullptr;
	std::function<void(const QString&)> searchHandler;

	QLineEdit* searchEdit = nullptr;
	QLineEdit* replaceEdit = nullptr;
	QPushButton* searchButton = nullptr;
	QPushButton* replaceAllButton = nullptr;
	QTreeWidget* results = nullptr;
	QLabel* status = nullptr;
	QPushButton* previousPage = nullptr;
	QPushButton* nextPage = nullptr;
	QLabel* pageLabel = nullptr;

	bool refreshScheduled = false;
	QString lastSignature;
	/// Номер страницы результатов (0-based) и последнее показанное текущее
	/// совпадение: при переходе к совпадению вне страницы список листается.
	int page = 0;
	int lastCurrent = -1;

	void setupUi();
	void startSearch();
	void replaceOne(int index);
	void replaceAll();
	void scheduleRefresh();
	void updateStatus();
	void rebuildPage();
	void setPage(int page);
	void selectCurrentRow();
	void updatePager(int count, int pages, int start, int end);
	static int pageCount(int count);
	int rowForIndex(int index) const;
};

ReplaceDialog::ReplaceDialog(PagedTextEditor* editor, QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->editor = editor;

	setWindowTitle(tr("Поиск и замена"));
	setObjectName(QStringLiteral("ReplaceDialog"));
	setModal(false);
	resize(680, 460);
	d->setupUi();

	if (d->editor) {
		setQuery(d->editor->searchQuery());
		connect(d->editor, &PagedTextEditor::searchCountChanged, this,
			[this](int matches) {
				// -1 — задача поиска запущена: старый список уже неактуален.
				if (matches < 0) {
					d->results->clear();
					d->lastSignature.clear();
					d->page = 0;
					d->lastCurrent = -1;
					d->updatePager(0, 1, 0, 0);
				}
				d->scheduleRefresh();
			});
		connect(d->editor, &PagedTextEditor::searchProgressChanged, this,
			[this] { d->scheduleRefresh(); });
		connect(d->editor, &PagedTextEditor::searchCurrentChanged, this,
			[this](int, int) { d->scheduleRefresh(); });
		connect(d->editor, &PagedTextEditor::contentChanged, this,
			[this] { d->scheduleRefresh(); });
	}
}

ReplaceDialog::~ReplaceDialog() = default;

void ReplaceDialog::Private::setupUi() {
	auto* layout = new QVBoxLayout(q);

	auto* searchRow = new QHBoxLayout();
	auto* searchLabel = new QLabel(ReplaceDialog::tr("Найти:"), q);
	searchEdit = new QLineEdit(q);
	searchEdit->setObjectName(QStringLiteral("ReplaceSearchEdit"));
	searchEdit->setClearButtonEnabled(true);
	searchEdit->setPlaceholderText(ReplaceDialog::tr("Текст для поиска"));
	searchButton = new QPushButton(ReplaceDialog::tr("Поиск"), q);
	searchButton->setObjectName(QStringLiteral("ReplaceSearchButton"));
	searchRow->addWidget(searchLabel);
	searchRow->addWidget(searchEdit, 1);
	searchRow->addWidget(searchButton);
	layout->addLayout(searchRow);

	auto* replaceRow = new QHBoxLayout();
	auto* replaceLabel = new QLabel(ReplaceDialog::tr("Заменить на:"), q);
	replaceEdit = new QLineEdit(q);
	replaceEdit->setObjectName(QStringLiteral("ReplaceTextEdit"));
	replaceEdit->setClearButtonEnabled(true);
	replaceEdit->setPlaceholderText(ReplaceDialog::tr("Текст замены"));
	replaceAllButton = new QPushButton(ReplaceDialog::tr("Заменить всё"), q);
	replaceAllButton->setObjectName(QStringLiteral("ReplaceAllButton"));
	replaceRow->addWidget(replaceLabel);
	replaceRow->addWidget(replaceEdit, 1);
	replaceRow->addWidget(replaceAllButton);
	layout->addLayout(replaceRow);

	status = new QLabel(q);
	status->setObjectName(QStringLiteral("ReplaceStatus"));
	layout->addWidget(status);

	results = new QTreeWidget(q);
	results->setObjectName(QStringLiteral("ReplaceResults"));
	results->setColumnCount(2);
	results->setHeaderHidden(true);
	results->setRootIsDecorated(false);
	results->setUniformRowHeights(true);
	results->setSelectionMode(QAbstractItemView::SingleSelection);
	results->setAlternatingRowColors(true);
	results->header()->setStretchLastSection(false);
	results->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	results->header()->setSectionResizeMode(1, QHeaderView::Fixed);
	results->setColumnWidth(1, 92);
	layout->addWidget(results, 1);

	// Постраничная навигация: в списке всегда одна страница результатов.
	auto* pagerRow = new QHBoxLayout();
	previousPage = new QPushButton(QStringLiteral("◀"), q);
	previousPage->setObjectName(QStringLiteral("ReplacePreviousPage"));
	previousPage->setToolTip(ReplaceDialog::tr("Предыдущая страница"));
	previousPage->setAutoDefault(false);
	nextPage = new QPushButton(QStringLiteral("▶"), q);
	nextPage->setObjectName(QStringLiteral("ReplaceNextPage"));
	nextPage->setToolTip(ReplaceDialog::tr("Следующая страница"));
	nextPage->setAutoDefault(false);
	pageLabel = new QLabel(q);
	pageLabel->setObjectName(QStringLiteral("ReplacePageLabel"));
	pageLabel->setAlignment(Qt::AlignCenter);
	pagerRow->addWidget(previousPage);
	pagerRow->addWidget(pageLabel, 1);
	pagerRow->addWidget(nextPage);
	layout->addLayout(pagerRow);

	auto* closeRow = new QHBoxLayout();
	closeRow->addStretch(1);
	auto* closeButton = new QPushButton(ReplaceDialog::tr("Закрыть"), q);
	closeRow->addWidget(closeButton);
	layout->addLayout(closeRow);

	QObject::connect(searchButton, &QPushButton::clicked, q,
		[this] { startSearch(); });
	QObject::connect(searchEdit, &QLineEdit::returnPressed, q,
		[this] { startSearch(); });
	QObject::connect(searchEdit, &QLineEdit::textChanged, q, [this](const QString& text) {
		// Совпадения прежнего запроса больше не относятся к строке.
		if (editor && text != editor->searchQuery()) {
			updateStatus();
		}
	});
	QObject::connect(replaceAllButton, &QPushButton::clicked, q,
		[this] { replaceAll(); });
	QObject::connect(previousPage, &QPushButton::clicked, q,
		[this] { setPage(page - 1); });
	QObject::connect(nextPage, &QPushButton::clicked, q,
		[this] { setPage(page + 1); });
	QObject::connect(closeButton, &QPushButton::clicked, q, &QDialog::close);
	QObject::connect(results, &QTreeWidget::itemDoubleClicked, q,
		[this](QTreeWidgetItem* item, int) {
			if (!item || !editor) {
				return;
			}
			editor->activateSearchMatch(item->data(0, Qt::UserRole).toInt());
		});

	updatePager(0, 1, 0, 0);
	updateStatus();
}

void ReplaceDialog::Private::startSearch() {
	if (!editor) {
		return;
	}

	const QString query = searchEdit->text();
	if (query.isEmpty()) {
		editor->setSearchQuery(QString());
		results->clear();
		lastSignature.clear();
		page = 0;
		lastCurrent = -1;
		updatePager(0, 1, 0, 0);
		updateStatus();
		return;
	}

	// Тот же запрос уже выполняется или выполнен: результат переиспользуем,
	// чтобы не запускать одну и ту же задачу поиска заново.
	if (editor->searchQuery() == query) {
		q->refreshResults();
		return;
	}

	if (searchHandler) {
		searchHandler(query);
	}
	else {
		editor->setSearchQuery(query);
	}
	updateStatus();
}

void ReplaceDialog::Private::replaceOne(int index) {
	if (!editor) {
		return;
	}

	if (!editor->replaceSearchMatch(index, replaceEdit->text())) {
		updateStatus();
		return;
	}

	// После правки поиск перезапускается сам; список обновится по сигналу.
	scheduleRefresh();
}

void ReplaceDialog::Private::replaceAll() {
	if (!editor) {
		return;
	}

	const QString query = searchEdit->text();
	if (query.isEmpty()) {
		updateStatus();
		return;
	}

	if (editor->searchQuery() != query) {
		startSearch();
		return;
	}

	const int replaced = editor->replaceAllSearchMatches(query, replaceEdit->text());
	if (replaced <= 0) {
		status->setText(ReplaceDialog::tr("Совпадений для замены нет"));
		return;
	}

	status->setText(ReplaceDialog::tr("Заменено: %1").arg(replaced));
	scheduleRefresh();
}

void ReplaceDialog::Private::scheduleRefresh() {
	if (refreshScheduled) {
		return;
	}

	refreshScheduled = true;
	QTimer::singleShot(0, q, [this] {
		refreshScheduled = false;
		q->refreshResults();
	});
}

void ReplaceDialog::Private::updateStatus() {
	if (!status) {
		return;
	}

	if (!editor || searchEdit->text().isEmpty()) {
		status->setText(ReplaceDialog::tr("Введите запрос и нажмите «Поиск»"));
		return;
	}

	if (editor->searchQuery() != searchEdit->text()) {
		status->setText(ReplaceDialog::tr("Запрос изменён — нажмите «Поиск»"));
		return;
	}

	if (editor->isSearching()) {
		status->setText(ReplaceDialog::tr("Поиск…"));
		return;
	}

	const int count = editor->searchMatchCount();
	if (count <= 0) {
		status->setText(ReplaceDialog::tr("Ничего не найдено"));
		return;
	}

	const int current = editor->currentSearchIndex();
	status->setText(current >= 0
		? ReplaceDialog::tr("Найдено: %1, текущее: %2").arg(count).arg(current + 1)
		: ReplaceDialog::tr("Найдено: %1").arg(count));
}

int ReplaceDialog::Private::pageCount(int count) {
	return qMax(1, (count + kResultsPageSize - 1) / kResultsPageSize);
}

void ReplaceDialog::Private::updatePager(int count, int pages, int start, int end) {
	if (!pageLabel || !previousPage || !nextPage) {
		return;
	}

	if (count <= 0) {
		pageLabel->setText(editor && editor->isSearching()
			? ReplaceDialog::tr("Поиск…")
			: ReplaceDialog::tr("Нет совпадений"));
		previousPage->setEnabled(false);
		nextPage->setEnabled(false);
		return;
	}

	pageLabel->setText(ReplaceDialog::tr("Страница %1 из %2 (%3–%4 из %5)")
		.arg(page + 1).arg(pages).arg(start + 1).arg(end).arg(count));
	previousPage->setEnabled(page > 0);
	nextPage->setEnabled(page + 1 < pages);
}

void ReplaceDialog::Private::rebuildPage() {
	if (!editor || !results) {
		return;
	}

	const auto& matches = editor->searchMatches();
	const int count = matches.size();
	const int pages = pageCount(count);
	page = qBound(0, page, pages - 1);
	const int start = page * kResultsPageSize;
	const int end = qMin(count, start + kResultsPageSize);

	results->setUpdatesEnabled(false);
	results->clear();
	for (int index = start; index < end; index++) {
		const auto& match = matches.at(index);
		const QString line = editor->lineText(match.line);
		const QString snippet = snippetFor(line, match.start);
		auto* item = new QTreeWidgetItem(results);
		item->setText(0, matchLabel(index, match, snippet));
		item->setData(0, Qt::UserRole, index);
		// Полная строка в подсказке может быть многомегабайтной.
		item->setToolTip(0, snippet);

		auto* replaceButton = new QToolButton(results);
		replaceButton->setText(ReplaceDialog::tr("Заменить"));
		replaceButton->setToolTip(ReplaceDialog::tr("Заменить этот фрагмент"));
		replaceButton->setAutoRaise(true);
		replaceButton->setObjectName(QStringLiteral("ReplaceOneButton"));
		QObject::connect(replaceButton, &QToolButton::clicked, q,
			[this, index] { replaceOne(index); });
		results->setItemWidget(item, 1, replaceButton);
	}
	results->setUpdatesEnabled(true);
	results->verticalScrollBar()->setValue(0);
	updatePager(count, pages, start, end);
}

void ReplaceDialog::Private::setPage(int newPage) {
	if (!editor) {
		return;
	}

	const int pages = pageCount(editor->searchMatches().size());
	const int bounded = qBound(0, newPage, pages - 1);
	if (bounded == page) {
		return;
	}

	page = bounded;
	rebuildPage();
	selectCurrentRow();
	updateStatus();
}

int ReplaceDialog::Private::rowForIndex(int index) const {
	if (index < 0) {
		return -1;
	}

	const int row = index - page * kResultsPageSize;
	if (row < 0 || row >= results->topLevelItemCount()) {
		return -1;
	}

	auto* item = results->topLevelItem(row);
	return item && item->data(0, Qt::UserRole).toInt() == index ? row : -1;
}

void ReplaceDialog::Private::selectCurrentRow() {
	if (!editor) {
		return;
	}

	const int row = rowForIndex(editor->currentSearchIndex());
	if (row < 0) {
		return;
	}

	auto* item = results->topLevelItem(row);
	if (results->currentItem() != item) {
		results->setCurrentItem(item);
		results->scrollToItem(item);
	}
}

void ReplaceDialog::setQuery(const QString& query) {
	d->searchEdit->setText(query);
	if (d->editor && d->editor->searchQuery() == query) {
		refreshResults();
	}
}

QString ReplaceDialog::query() const {
	return d->searchEdit->text();
}

void ReplaceDialog::setSearchHandler(std::function<void(const QString&)> handler) {
	d->searchHandler = std::move(handler);
}

void ReplaceDialog::refreshResults() {
	if (!d->editor) {
		return;
	}

	// Пока идёт задача, окончательного списка нет: не строим «пустую»
	// страницу и не мигаем «Ничего не найдено».
	if (d->editor->isSearching()) {
		d->updateStatus();
		return;
	}

	const auto& matches = d->editor->searchMatches();
	const int count = matches.size();
	const int current = d->editor->currentSearchIndex();
	const int pages = d->Private::pageCount(count);
	const QString signature = d->editor->searchQuery()
		+ QLatin1Char('\n') + QString::number(count);

	if (signature != d->lastSignature) {
		// Новый результат: показываем страницу с текущим совпадением (при
		// поиске это обычно первое найденное), иначе первую.
		d->lastSignature = signature;
		d->page = current >= 0 ? current / kResultsPageSize : 0;
		d->page = qBound(0, d->page, pages - 1);
		d->lastCurrent = current;
		d->rebuildPage();
	}
	else if (current >= 0 && current != d->lastCurrent
		&& current / kResultsPageSize != d->page) {
		// Переход к совпадению на другой странице (например, «следующее»
		// в строке поиска документа) листает список к нему.
		d->page = qBound(0, current / kResultsPageSize, pages - 1);
		d->lastCurrent = current;
		d->rebuildPage();
	}
	else if (current < 0) {
		d->lastCurrent = -1;
	}

	if (current >= 0) {
		d->selectCurrentRow();
	}

	d->updateStatus();
}
