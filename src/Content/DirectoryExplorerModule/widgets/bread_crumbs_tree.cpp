#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"

#include <QAction>
#include <QApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QToolButton>

namespace {

struct Crumb {
	QString label;
	DirectoryAddress address;
	bool navigable = true;
};

QList<DirectoryAddress> parentChain(const DirectoryAddress& address) {
	QList<DirectoryAddress> chain;
	auto current = std::optional<DirectoryAddress>(address);
	while (current.has_value()) {
		chain.prepend(*current);
		current = current->parent();
	}
	return chain;
}

QString labelFor(const DirectoryAddress& address) {
	if (address.isDriveRoot()) {
#ifdef Q_OS_WIN
		return QStringLiteral("Компьютер");
#else
		return QStringLiteral("/");
#endif
	}

	if (address.scheme() == DirectoryAddress::Scheme::Http
		|| address.scheme() == DirectoryAddress::Scheme::Https) {
		if (address.path() == QLatin1String("/")) {
			return address.authority();
		}
	}

	if (address.scheme() == DirectoryAddress::Scheme::Zip && address.isArchiveRoot()) {
		return QFileInfo(address.archivePath()).fileName();
	}

	const auto name = address.fileName();
	return name.isEmpty() ? address.displayPath() : name;
}

QList<Crumb> makeCrumbs(const DirectoryAddress& address) {
	QList<Crumb> crumbs;
	if (!address.isValid()) {
		return crumbs;
	}

	if (address.scheme() == DirectoryAddress::Scheme::Zip) {
		const auto archiveRoot = DirectoryAddress(DirectoryAddress::Scheme::Zip, QString(),
			QString(), address.archivePath(), QString());
		crumbs.append({ labelFor(archiveRoot), archiveRoot, true });

		DirectoryAddress current = archiveRoot;
		for (const auto& part : address.innerPath().split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
			current = current.child(part);
			crumbs.append({ part, current, true });
		}

		// Последний элемент всегда совпадает с текущим адресом.
		if (address.isArchiveRoot()) {
			return crumbs;
		}
		return crumbs;
	}

	if (address.scheme() == DirectoryAddress::Scheme::Lan
		|| (address.scheme() == DirectoryAddress::Scheme::File && !address.authority().isEmpty())) {
		crumbs.append({ QStringLiteral("\\\\") + address.authority(), DirectoryAddress(), false });
		for (const auto& level : parentChain(address)) {
			crumbs.append({ labelFor(level), level, true });
		}
		return crumbs;
	}

	for (const auto& level : parentChain(address)) {
		crumbs.append({ labelFor(level), level, true });
	}

	return crumbs;
}

/// Элемент текущего уровня (последний в крошках) — не кнопка, а метка:
/// по нему некуда переходить, но он должен быть заметен.
QLabel* makeCurrentLabel(const QString& text, const DirectoryAddress& address,
	QWidget* parent) {
	auto* label = new QLabel(text, parent);
	label->setObjectName(QStringLiteral("BreadCrumbCurrent"));
	label->setProperty("current", true);
	label->setToolTip(address.toString());
	label->setTextInteractionFlags(Qt::NoTextInteraction);
	return label;
}

} // namespace

class BreadCrumbsTree::Private {
public:
	explicit Private(BreadCrumbsTree* parent, DirectoryExplorerService* explorer)
		: q(parent)
		, service(explorer) {
	}

	BreadCrumbsTree* q;
	DirectoryExplorerService* service = nullptr;
	DirectoryAddress address;

	QHBoxLayout* row = nullptr;
	QToolButton* editButton = nullptr;
	QWidget* crumbsHost = nullptr;
	QLineEdit* editor = nullptr;
	bool editing = false;
	bool showHidden = false;

	void createUi();
	void rebuildCrumbs();
	void showSiblingsMenu(QToolButton* button, const DirectoryAddress& parentAddress);
	void switchToEditing(bool enabled);
	void submitEditor();
	void updateEditButton();
};

void BreadCrumbsTree::Private::createUi() {
	row = new QHBoxLayout(q);
	// Внутренние отступы не задаются кодом: их определяет тема через
	// padding кнопок и элементов пути в directory-explorer.qss.
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(0);

	editButton = new QToolButton(q);
	editButton->setObjectName(QStringLiteral("BreadCrumbsEditButton"));
	editButton->setText(QStringLiteral("✎"));
	editButton->setToolTip(BreadCrumbsTree::tr("Изменить адрес вручную (Ctrl+L)"));
	editButton->setAutoRaise(true);
	editButton->setFocusPolicy(Qt::NoFocus);
	row->addWidget(editButton, 0);

	crumbsHost = new QWidget(q);
	crumbsHost->setObjectName(QStringLiteral("BreadCrumbsList"));
	row->addWidget(crumbsHost, 1);

	editor = new QLineEdit(q);
	editor->setObjectName(QStringLiteral("BreadCrumbsEditor"));
	editor->setPlaceholderText(BreadCrumbsTree::tr("file:///C:/, lan://server/share, zip://..., http://..."));
	editor->setClearButtonEnabled(true);
	editor->hide();
	editor->installEventFilter(q);
	row->addWidget(editor, 1);

	QObject::connect(editButton, &QToolButton::clicked, q, [this] {
		if (editing) {
			submitEditor();
			return;
		}

		switchToEditing(true);
	});
	QObject::connect(editor, &QLineEdit::returnPressed, q, [this] {
		submitEditor();
	});
}

void BreadCrumbsTree::Private::updateEditButton() {
	if (!editButton) {
		return;
	}

	editButton->setText(editing ? QStringLiteral("✓") : QStringLiteral("✎"));
	editButton->setToolTip(editing ? BreadCrumbsTree::tr("Применить адрес")
		: BreadCrumbsTree::tr("Изменить адрес вручную (Ctrl+L)"));
}

void BreadCrumbsTree::Private::switchToEditing(bool enabled) {
	if (!editor || !crumbsHost || !editButton) {
		return;
	}

	editing = enabled;
	if (enabled) {
		editor->setText(address.toString());
		editor->show();
		editor->setFocus(Qt::ShortcutFocusReason);
		editor->selectAll();
		crumbsHost->hide();
	}
	else {
		editor->hide();
		crumbsHost->show();
	}

	updateEditButton();
}

void BreadCrumbsTree::Private::submitEditor() {
	if (!editing || !editor || !service) {
		return;
	}

	QString error;
	const auto resolved = service->resolve(editor->text(), address, &error);
	if (!resolved) {
		emit q->errorOccurred(error);
		editor->setFocus(Qt::OtherFocusReason);
		editor->selectAll();
		return;
	}

	// Режим ввода остаётся включённым: панель скроет его сама, когда
	// успешно перейдёт по адресу (setAddress перестроит крошки). Если
	// переход не удался, пользователь продолжает правку с тем же текстом.
	emit q->addressActivated(*resolved);
}

void BreadCrumbsTree::Private::showSiblingsMenu(QToolButton* button,
	const DirectoryAddress& parentAddress) {
	QMenu menu(q);
	if (!service || !parentAddress.isValid()) {
		auto* disabled = menu.addAction(BreadCrumbsTree::tr("Список каталогов недоступен"));
		disabled->setEnabled(false);
	}
	else {
		QString error;
		const auto entries = service->list(parentAddress, error);
		int directories = 0;
		if (!error.isEmpty()) {
			auto* disabled = menu.addAction(error);
			disabled->setEnabled(false);
		}
		else {
			for (const auto& entry : entries) {
				if (!entry.isDirectory || (entry.isHidden && !showHidden)) {
					continue;
				}

				directories++;
				auto* action = menu.addAction(QStringLiteral("📁 %1").arg(entry.name));
				QObject::connect(action, &QAction::triggered, q, [this, entry] {
					emit q->addressActivated(entry.address);
				});
			}

			if (directories == 0) {
				auto* disabled = menu.addAction(BreadCrumbsTree::tr("Подкаталогов нет"));
				disabled->setEnabled(false);
			}
		}
	}

	menu.exec(button->mapToGlobal(QPoint(0, button->height())));
}

void BreadCrumbsTree::Private::rebuildCrumbs() {
	if (!row || !q) {
		return;
	}

	if (editor) {
		editor->hide();
	}
	editing = false;
	updateEditButton();

	if (crumbsHost) {
		row->removeWidget(crumbsHost);
		crumbsHost->deleteLater();
	}

	crumbsHost = new QWidget(q);
	crumbsHost->setObjectName(QStringLiteral("BreadCrumbsList"));
	auto* layout = new QHBoxLayout(crumbsHost);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	const auto crumbs = makeCrumbs(address);
	for (int i = 0; i < crumbs.size(); i++) {
		const auto& crumb = crumbs.at(i);
		const bool current = i == crumbs.size() - 1;

		if (i > 0) {
			auto* separator = new QToolButton(crumbsHost);
			separator->setObjectName(QStringLiteral("BreadCrumbSeparator"));
			separator->setText(QStringLiteral("▶"));
			separator->setAutoRaise(true);
			separator->setFocusPolicy(Qt::NoFocus);
			separator->setToolTip(BreadCrumbsTree::tr("Выбрать каталог на этом уровне"));
			const auto parentAddress = crumbs.at(i - 1).address;
			QObject::connect(separator, &QToolButton::clicked, q,
				[this, separator, parentAddress] {
					showSiblingsMenu(separator, parentAddress);
				});
			layout->addWidget(separator, 0);
		}

		if (current) {
			layout->addWidget(makeCurrentLabel(crumb.label, crumb.address, crumbsHost), 0);
			continue;
		}

		if (!crumb.navigable) {
			auto* host = new QLabel(crumb.label, crumbsHost);
			host->setObjectName(QStringLiteral("BreadCrumbHost"));
			layout->addWidget(host, 0);
			continue;
		}

		auto* segment = new QToolButton(crumbsHost);
		segment->setObjectName(QStringLiteral("BreadCrumbSegment"));
		segment->setText(crumb.label);
		segment->setAutoRaise(true);
		segment->setFocusPolicy(Qt::NoFocus);
		segment->setToolTip(crumb.address.toString());
		const auto target = crumb.address;
		QObject::connect(segment, &QToolButton::clicked, q, [this, target] {
			emit q->addressActivated(target);
		});
		layout->addWidget(segment, 0);
	}

	layout->addStretch(1);
	row->insertWidget(1, crumbsHost, 1);
	crumbsHost->show();
}

BreadCrumbsTree::BreadCrumbsTree(DirectoryExplorerService* service, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this, service)) {
	setObjectName(QStringLiteral("BreadCrumbsTree"));
	d->createUi();
}

BreadCrumbsTree::~BreadCrumbsTree() = default;

void BreadCrumbsTree::setAddress(const DirectoryAddress& address) {
	d->address = address;
	d->rebuildCrumbs();
}

DirectoryAddress BreadCrumbsTree::address() const {
	return d->address;
}

void BreadCrumbsTree::startEditing() {
	d->switchToEditing(true);
}

void BreadCrumbsTree::cancelEditing() {
	d->switchToEditing(false);
}

bool BreadCrumbsTree::isEditing() const {
	return d->editing;
}

void BreadCrumbsTree::setShowHidden(bool showHidden) {
	d->showHidden = showHidden;
}

bool BreadCrumbsTree::showHidden() const {
	return d->showHidden;
}

QLineEdit* BreadCrumbsTree::lineEdit() const {
	return d->editor;
}

void BreadCrumbsTree::mouseDoubleClickEvent(QMouseEvent* event) {
	if (event->button() == Qt::LeftButton && !d->editing) {
		startEditing();
		event->accept();
		return;
	}

	QWidget::mouseDoubleClickEvent(event);
}

bool BreadCrumbsTree::eventFilter(QObject* watched, QEvent* event) {
	if (watched == d->editor && event) {
		switch (event->type()) {
		case QEvent::KeyPress: {
			auto* keyEvent = static_cast<QKeyEvent*>(event);
			if (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab) {
				emit panelSwitchRequested(keyEvent->key() == Qt::Key_Tab
					&& !(keyEvent->modifiers() & Qt::ShiftModifier));
				return true;
			}
			if (keyEvent->key() == Qt::Key_Escape) {
				cancelEditing();
				return true;
			}
			break;
		}
		case QEvent::FocusOut:
			if (d->editing && QApplication::focusWidget() != d->editButton) {
				cancelEditing();
			}
			break;
		default:
			break;
		}
	}

	return QWidget::eventFilter(watched, event);
}
