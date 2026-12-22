#include "Libs/DocumentsUI/ui/doc_area.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QLabel>
#include <QMimeData>
#include <QStackedWidget>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>

namespace {
/// Локальные файлы из mime-данных перетаскивания. Каталоги и нелокальные
/// адреса пропускаются: бросить в область документов можно только файл —
/// он открывается в новом документе. Пустой результат означает, что
/// перетаскивание области не принадлежит.
QStringList localFiles(const QMimeData* mimeData) {
	QStringList files;
	if (!mimeData || !mimeData->hasUrls()) {
		return files;
	}

	for (const auto& url : mimeData->urls()) {
		if (!url.isLocalFile()) {
			continue;
		}

		const QFileInfo info(url.toLocalFile());
		if (!info.isFile()) {
			continue;
		}

		files.append(info.absoluteFilePath());
	}

	return files;
}
} // namespace

struct DocumentArea::Private {
	QStackedWidget* stack = nullptr;
	QWidget* emptyPage = nullptr;
	QList<DocumentWidget*> docs;
};

DocumentArea::DocumentArea(QWidget* parent)
	: QWidget(parent), d(std::make_unique<Private>()) {
	setObjectName(QStringLiteral("DocumentArea"));
	setAttribute(Qt::WA_StyledBackground);
	// Перетаскивание файла из проводника ОС открывает диалог нового документа.
	setAcceptDrops(true);

	auto* lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);

	d->stack = new QStackedWidget(this);
	// Правило системы: контент документа не растягивает и не двигает главное
	// окно. Минимальный размер стека задан явно (1 px), иначе минимум страницы
	// (длинная строка, широкий редактор) через QStackedLayout доходит до
	// QMainWindow и увеличивает окно. Документ, которому не хватило места,
	// просто обрезается.
	d->stack->setMinimumSize(1, 1);
	lay->addWidget(d->stack);

	d->emptyPage = new QWidget;
	d->emptyPage->setObjectName(QStringLiteral("EmptyPage"));
	d->emptyPage->setAttribute(Qt::WA_StyledBackground);
	auto* el = new QVBoxLayout(d->emptyPage);
	auto* hint = new QLabel(tr("Нет открытых документов\n\nCtrl+N — новый документ"), d->emptyPage);
	hint->setObjectName(QStringLiteral("EmptyHint"));
	hint->setAlignment(Qt::AlignCenter);
	el->addWidget(hint);
	d->stack->addWidget(d->emptyPage);

	connect(d->stack, &QStackedWidget::currentChanged, this, [this] {
		emit currentDocumentChanged(currentDocument());
	});
}

DocumentArea::~DocumentArea() {
	// ВАЖНО (ловушка PIMPL + Qt): дочерние виджеты удаляются в ~QWidget,
	// т.е. ПОСЛЕ уничтожения d. QStackedWidget при удалении страниц может
	// эмитить currentChanged -> наша лямбда обратится к уже удалённому d.
	d->stack->disconnect(this);
	for (auto* doc : d->docs)
		doc->disconnect(this);
	// Закрытые документы ждут deleteLater и до этого остаются дочерними
	// виджетами стека: их сигнал destroyed тоже нельзя доставлять сюда.
	for (auto* doc : d->stack->findChildren<DocumentWidget*>())
		doc->disconnect(this);
}

void DocumentArea::addDocument(DocumentWidget* doc) {
	if (!doc || d->docs.contains(doc))
		return;
	d->docs.append(doc);
	connect(doc, &QObject::destroyed, this, [this, doc] {
		if (!d->docs.removeOne(doc))
			return;
		emit documentDestroyed(doc);
		if (d->docs.isEmpty())
			d->stack->setCurrentWidget(d->emptyPage);
	});
	d->stack->addWidget(doc);
	emit documentAdded(doc);
	setCurrentDocument(doc);
}

bool DocumentArea::closeDocument(DocumentWidget* doc) {
	if (!doc || !d->docs.contains(doc))
		return true;

	if (doc->isModified())
		setCurrentDocument(doc); // показать пользователю, о чём спрашиваем

	if (!doc->close()) // -> closeEvent -> maybeClose()
		return false;

	const int idx = d->docs.indexOf(doc);
	const bool wasCurrent = (d->stack->currentWidget() == doc);

	emit documentAboutToClose(doc);
	d->docs.removeAt(idx);
	d->stack->removeWidget(doc);
	// removeWidget не меняет родителя: иначе закрытый документ останется
	// дочерним для стека и будет уничтожен вместе с ним после deleteLater.
	doc->setParent(nullptr);
	doc->deleteLater();                 // deleteLater: мы можем быть внутри его сигнала

	if (wasCurrent) {
		if (d->docs.isEmpty())
			d->stack->setCurrentWidget(d->emptyPage);
		else
			setCurrentDocument(d->docs.at(qMin(idx, int(d->docs.size()) - 1)));
	}

	return true;
}

bool DocumentArea::closeAll() {
	const auto docs = d->docs;
	for (auto* doc : docs)
		if (!closeDocument(doc))
			return false;
	return true;
}

bool DocumentArea::closeOthers(DocumentWidget* keep) {
	if (!keep || !d->docs.contains(keep)) {
		return false;
	}

	const auto docs = d->docs;
	for (auto* doc : docs) {
		if (doc != keep && !closeDocument(doc)) {
			return false;
		}
	}
	return true;
}

void DocumentArea::setCurrentDocument(DocumentWidget* doc) {
	if (!doc || !d->docs.contains(doc)) return;
	d->stack->setCurrentWidget(doc);
	doc->setFocus();
}

DocumentWidget* DocumentArea::currentDocument() const {
	return qobject_cast<DocumentWidget*>(d->stack->currentWidget());
}

QList<DocumentWidget*> DocumentArea::documents() const {
	return d->docs;
}

void DocumentArea::dragEnterEvent(QDragEnterEvent* event) {
	// Приходит от вложенных виджетов зоны, которые сброс не обрабатывают:
	// Qt передаёт событие ближайшему предку с acceptDrops.
	if (localFiles(event->mimeData()).isEmpty()) {
		event->ignore();
		return;
	}

	event->acceptProposedAction();
}

void DocumentArea::dragMoveEvent(QDragMoveEvent* event) {
	// Подтверждаем приём при движении над областью, иначе курсор «запрещено».
	if (localFiles(event->mimeData()).isEmpty()) {
		event->ignore();
		return;
	}

	event->acceptProposedAction();
}

void DocumentArea::dropEvent(QDropEvent* event) {
	const auto files = localFiles(event->mimeData());
	if (files.isEmpty()) {
		event->ignore();
		return;
	}

	// Открытие файла сопровождается диалогом выбора типа документа, поэтому
	// за одно перетаскивание обрабатывается только первый файл.
	event->acceptProposedAction();
	emit fileDropped(files.first());
}
