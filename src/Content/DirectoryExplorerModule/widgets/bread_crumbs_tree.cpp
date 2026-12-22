#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Content/DirectoryExplorerModule/models/directory_search_address.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"

#include <QAction>
#include <QScopedValueRollback>
#include <QApplication>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QMenu>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QToolButton>

namespace {

/// Ключ диска для запоминания последнего пути (`C:`).
std::optional<QString> driveKey(const DirectoryAddress& address) {
	if (!address.isValid()
		|| address.scheme() != DirectoryAddress::Scheme::File
		|| !address.authority().isEmpty()) {
		return std::nullopt;
	}

	const QString path = address.nativePath();
	if (path.size() < 2 || !path.at(0).isLetter()
		|| path.at(1) != QLatin1Char(':')) {
		return std::nullopt;
	}

	return path.left(2).toUpper();
}

struct Crumb {
	QString label;
	DirectoryAddress address;
	bool navigable = true;
	/// Корень «Компьютер»: по нажатию открывается список дисков.
	bool drivesMenu = false;
};

/// Имена длиннее этого числа сокращаются при нехватке места. Короткие
/// имена не трогаются: их нечитаемое усечение хуже перехода на «...».
constexpr int kCrumbElideLimit = 16;
/// Ниже этого значения сокращать имена смысла нет: путь уже не прочесть.
constexpr int kCrumbElideFloor = 8;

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
		return QStringLiteral("💻");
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
#ifdef Q_OS_WIN
		// Для сетевых путей тоже начинаем с «Компьютера»: из его меню можно
		// перейти на локальный диск, а ниже остаётся сам сетевой путь.
		const auto root = DirectoryAddress::root();
		crumbs.append({ labelFor(root), root, true, true });
#endif
		crumbs.append({ QStringLiteral("\\\\") + address.authority(), DirectoryAddress(), false });
		for (const auto& level : parentChain(address)) {
			crumbs.append({ labelFor(level), level, true, false });
		}
		return crumbs;
	}

	for (const auto& level : parentChain(address)) {
#ifdef Q_OS_WIN
		const bool drivesMenu = level.isDriveRoot();
#else
		const bool drivesMenu = false;
#endif
		crumbs.append({ labelFor(level), level, true, drivesMenu });
	}

	return crumbs;
}

/// Текущий элемент пути: текст сокращается по правому краю, если места
/// не хватает, но минимальная ширина виджета остаётся нулевой — иначе
/// длинный путь снова задаёт минимальную ширину панели.
class ElidedCrumbLabel : public QLabel {
public:
	ElidedCrumbLabel(const QString& text, QWidget* parent)
		: QLabel(parent)
		, _fullText(text) {
		setToolTip(text);
		updateText();
	}

	QSize minimumSizeHint() const override {
		return QSize(0, QLabel::minimumSizeHint().height());
	}

	QSize sizeHint() const override {
		const QFontMetrics metrics(font());
		return QSize(metrics.horizontalAdvance(_fullText) + 2,
			QLabel::minimumSizeHint().height());
	}

protected:
	void resizeEvent(QResizeEvent* event) override {
		QLabel::resizeEvent(event);
		updateText();
	}

private:
	void updateText() {
		// Короткое имя не сокращается: правило крошек — усекать только имена
		// длиннее kCrumbElideLimit символов.
		if (_fullText.size() <= kCrumbElideLimit) {
			QLabel::setText(_fullText);
			return;
		}
		const int available = qMax(0, width() - 2);
		QLabel::setText(fontMetrics().elidedText(_fullText, Qt::ElideRight,
			available));
	}

	QString _fullText;
};

/// Элемент текущего уровня (последний в крошках) — не кнопка, а метка:
/// по нему некуда переходить, но он должен быть заметен.
QLabel* makeCurrentLabel(const QString& text, const DirectoryAddress& address,
	QWidget* parent) {
	auto* label = new ElidedCrumbLabel(text, parent);
	label->setObjectName(QStringLiteral("BreadCrumbCurrent"));
	label->setProperty("current", true);
	label->setToolTip(address.toString());
	label->setTextInteractionFlags(Qt::NoTextInteraction);
	return label;
}

} // namespace

class BreadCrumbsTree::Private {
public:
	struct CrumbItem {
		QWidget* separator = nullptr;
		QWidget* widget = nullptr;
		QString fullText;
	};

	explicit Private(BreadCrumbsTree* parent, DirectoryExplorerService* explorer)
		: q(parent)
		, service(explorer) {
	}

	BreadCrumbsTree* q;
	DirectoryExplorerService* service = nullptr;
	DirectoryAddress address;

	QHBoxLayout* row = nullptr;
	QToolButton* editButton = nullptr;
	/// Тип адреса в режиме правки (file, lan, zip, http...).
	QComboBox* schemeBox = nullptr;
	/// Текущая метка пути и кнопка выбора после неё: держим их рядом,
	/// чтобы кнопка не уезжала в правый край адресной строки.
	QLabel* currentLabel = nullptr;
	QToolButton* currentPicker = nullptr;
	/// Защита от повторного входа: изменение ширины метки вызывает
	/// перестройку раскладки, а она — снова пересчёт видимости.
	bool updatingVisibility = false;
	QWidget* crumbsHost = nullptr;
	QLineEdit* editor = nullptr;
	QToolButton* ellipsis = nullptr;
	QList<Crumb> crumbs;
	QList<CrumbItem> crumbItems;
	int hiddenStart = 1;
	bool editing = false;
	bool showHidden = false;
	/// Подсистема отображения, если она отличается от схемы адреса: в
	/// результатах поиска путь показывается как каталог, а источник — `search`.
	QString sourceAddress;
	/// Последний посещённый каталог на каждом диске, отдельно для панели.
	QHash<QString, DirectoryAddress> drivePaths;

	void createUi();
	void rebuildCrumbs();
	void updateCrumbVisibility();
	void showHiddenCrumbsMenu();
	static QString schemeOf(const QString& text);
	static QString textWithoutScheme(const QString& text);
	static QString fullAddress(const QString& scheme, const QString& text);
	void fillDrivesMenu(QMenu* menu, const DirectoryAddress& rootAddress);
	void fillChildrenMenu(QMenu* menu);
	/// Кнопка выбора каталога внутри текущего адреса.
	QToolButton* createChildrenPicker(QWidget* host);
	void applySchemeFromBox();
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

	// Тип адреса: список схем известен заранее, поэтому это комбобокс,
	// а сам адрес внутри типа правится в текстовом поле.
	schemeBox = new QComboBox(q);
	schemeBox->setObjectName(QStringLiteral("BreadCrumbsScheme"));
	schemeBox->setToolTip(BreadCrumbsTree::tr("Тип адреса"));
	schemeBox->hide();
	row->addWidget(schemeBox, 0);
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
	QObject::connect(schemeBox, &QComboBox::currentIndexChanged, q, [this] {
		applySchemeFromBox();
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
		// Схема адреса выбирается комбобоксом, поэтому в поле она не пишется:
		// пользователь вставляет путь как есть («C:/dir» или «C:\dir»).
		const QString scheme = q->sourceName();
		if (schemeBox) {
			const QSignalBlocker block(schemeBox);
			schemeBox->clear();
			QStringList schemes = service ? service->schemes() : QStringList();
			if (schemes.isEmpty()) {
				schemes = { QStringLiteral("file"), QStringLiteral("lan"),
					QStringLiteral("zip"), QStringLiteral("http") };
			}
			if (!schemes.contains(QStringLiteral("search"))) {
				schemes.append(QStringLiteral("search"));
			}
			schemeBox->addItems(schemes);
			const auto index = schemeBox->findText(q->sourceName());
			schemeBox->setCurrentIndex(index >= 0 ? index : 0);
			schemeBox->show();
		}
		editor->setText(q->pathText());
		editor->show();
		editor->setFocus(Qt::ShortcutFocusReason);
		editor->selectAll();
		crumbsHost->hide();
	}
	else {
		editor->hide();
		if (schemeBox) {
			schemeBox->hide();
		}
		crumbsHost->show();
	}

	updateEditButton();
}

void BreadCrumbsTree::Private::submitEditor() {
	if (!editing || !editor || !service) {
		return;
	}

	QString scheme = schemeBox ? schemeBox->currentText()
		: QStringLiteral("file");
	QString text = editor->text().trimmed();

	// Полный адрес с префиксом подсистемы распознаётся: подсистема выбирается
	// в комбобоксе, а в поле остаётся только путь внутри неё.
	const int separator = text.indexOf(QStringLiteral("://"));
	if (separator > 0) {
		const QString typedScheme = text.left(separator).toLower();
		if (!schemeBox || schemeBox->findText(typedScheme) < 0) {
			emit q->errorOccurred(BreadCrumbsTree::tr("Неизвестная подсистема: %1")
				.arg(typedScheme));
			editor->setFocus(Qt::OtherFocusReason);
			editor->selectAll();
			return;
		}

		scheme = typedScheme;
		text = text.mid(separator + 3);
		if (scheme == QLatin1String("file") && text.startsWith(QLatin1Char('/'))) {
			text = text.mid(1);
		}

		{
			const QSignalBlocker block(schemeBox);
			schemeBox->setCurrentIndex(schemeBox->findText(scheme));
		}
		editor->setText(text);
	}

	// `search` — не каталог, а поиск: панель применит его как поиск.
	if (scheme == QLatin1String("search")) {
		switchToEditing(false);
		emit q->addressTyped(scheme, text);
		return;
	}

	const QString full = fullAddress(scheme, text);
	QString error;
	const auto resolved = service->resolve(full, address, &error);
	if (!resolved) {
		emit q->errorOccurred(error);
		editor->setFocus(Qt::OtherFocusReason);
		editor->selectAll();
		return;
	}

	// Режим ввода остаётся включённым: панель скроет его сама, когда
	// успешно перейдёт по адресу (setAddress перестроит крошки). Если
	// переход не удался, пользователь продолжает правку с тем же текстом.
	// Для того же адреса перехода не будет — закрываем правку сами.
	if (*resolved == address) {
		switchToEditing(false);
	}
	emit q->addressActivated(*resolved);
}

void BreadCrumbsTree::Private::fillDrivesMenu(QMenu* menu,
	const DirectoryAddress& rootAddress) {
	if (!menu) {
		return;
	}

	menu->clear();

	if (!service || !rootAddress.isValid()) {
		auto* disabled = menu->addAction(
			BreadCrumbsTree::tr("Список дисков недоступен"));
		disabled->setEnabled(false);
		return;
	}

	auto* computer = menu->addAction(
		BreadCrumbsTree::tr("Компьютер — все диски"));
	computer->setToolTip(rootAddress.toString());
	QObject::connect(computer, &QAction::triggered, q, [this, rootAddress] {
		emit q->addressActivated(rootAddress);
	});
	menu->addSeparator();

	QString error;
	const auto entries = service->list(rootAddress, error);
	if (!error.isEmpty()) {
		auto* disabled = menu->addAction(error);
		disabled->setEnabled(false);
		return;
	}

	int drives = 0;
	for (const auto& entry : entries) {
		if (!entry.isDirectory) {
			continue;
		}

		drives++;
		QString label = QStringLiteral("💽 %1").arg(entry.name);
		if (!entry.type.isEmpty()) {
			label += QStringLiteral(" — %1").arg(entry.type);
		}

		// При смене диска возвращаемся на последний каталог, который
		// открывали на этом диске. Если каталог исчез — открываем корень.
		DirectoryAddress target = entry.address;
		if (const auto key = driveKey(entry.address)) {
			const auto remembered = drivePaths.constFind(*key);
			if (remembered != drivePaths.constEnd() && remembered->isValid()) {
				QString statError;
				const auto stat = service->stat(*remembered, statError);
				if (stat && stat->isDirectory) {
					target = *remembered;
				}
			}
		}

		auto* action = menu->addAction(label);
		action->setToolTip(target.toString());
		QObject::connect(action, &QAction::triggered, q, [this, target] {
			emit q->addressActivated(target);
		});
	}

	if (drives == 0) {
		auto* disabled = menu->addAction(BreadCrumbsTree::tr("Диски не найдены"));
		disabled->setEnabled(false);
	}
}

QString BreadCrumbsTree::Private::schemeOf(const QString& text) {
	const int separator = text.indexOf(QStringLiteral("://"));
	if (separator <= 0) {
		return QStringLiteral("file");
	}

	return text.left(separator).toLower();
}

QString BreadCrumbsTree::Private::textWithoutScheme(const QString& text) {
	const int separator = text.indexOf(QStringLiteral("://"));
	if (separator <= 0) {
		return text;
	}

	const QString rest = text.mid(separator + 3);
	// У `file:///C:/dir` остаток начинается с `/`, у остальных схем — нет.
	if (schemeOf(text) == QLatin1String("file") && rest.startsWith(QLatin1Char('/'))) {
		return rest.mid(1);
	}

	return rest;
}

QString BreadCrumbsTree::Private::fullAddress(const QString& scheme,
	const QString& text) {
	if (text.contains(QStringLiteral("://"))) {
		return text;
	}

	// Путь Windows или относительный путь: `file` разбирается как есть,
	// остальным схемам префикс дописывается.
	if (scheme == QLatin1String("file")) {
		return text;
	}

	return QStringLiteral("%1://%2").arg(scheme, text);
}

void BreadCrumbsTree::Private::applySchemeFromBox() {
	// Тип адреса хранится в комбобоксе: в поле остаётся только сам адрес,
	// поэтому менять текст при смене типа не нужно.
}
QToolButton* BreadCrumbsTree::Private::createChildrenPicker(QWidget* host) {
	auto* picker = new QToolButton(host);
	picker->setObjectName(QStringLiteral("BreadCrumbPicker"));
	picker->setText(QStringLiteral("▶"));
	picker->setAccessibleName(BreadCrumbsTree::tr("Выбрать каталог внутри"));
	picker->setAutoRaise(true);
	picker->setFocusPolicy(Qt::NoFocus);
	picker->setPopupMode(QToolButton::InstantPopup);
	picker->setCursor(Qt::PointingHandCursor);
	picker->setToolTip(BreadCrumbsTree::tr("Выбрать каталог внутри — идти дальше по пути"));
	auto* children = new QMenu(picker);
	QObject::connect(children, &QMenu::aboutToShow, q,
		[this, children] { fillChildrenMenu(children); });
	picker->setMenu(children);
	return picker;
}

void BreadCrumbsTree::Private::fillChildrenMenu(QMenu* menu) {
	menu->clear();
	if (!service || !address.isValid()) {
		auto* disabled = menu->addAction(BreadCrumbsTree::tr("Список каталогов недоступен"));
		disabled->setEnabled(false);
		return;
	}

	QString error;
	const auto entries = service->list(address, error);
	if (!error.isEmpty()) {
		auto* disabled = menu->addAction(error);
		disabled->setEnabled(false);
		return;
	}

	int directories = 0;
	for (const auto& entry : entries) {
		if (!entry.isDirectory || (entry.isHidden && !showHidden)) {
			continue;
		}

		directories++;
		auto* action = menu->addAction(QStringLiteral("📁 %1").arg(entry.name));
		QObject::connect(action, &QAction::triggered, q, [this, entry] {
			emit q->addressActivated(entry.address);
		});
	}

	if (directories == 0) {
		auto* disabled = menu->addAction(BreadCrumbsTree::tr("Подкаталогов нет"));
		disabled->setEnabled(false);
	}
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
	currentLabel = nullptr;
	currentPicker = nullptr;

	crumbs = makeCrumbs(address);
	crumbItems.clear();
	hiddenStart = 1;

	crumbsHost = new QWidget(q);
	crumbsHost->setObjectName(QStringLiteral("BreadCrumbsList"));
	crumbsHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	crumbsHost->setMinimumWidth(0);
	auto* layout = new QHBoxLayout(crumbsHost);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->setSizeConstraint(QLayout::SetNoConstraint);

	ellipsis = new QToolButton(crumbsHost);
	ellipsis->setObjectName(QStringLiteral("BreadCrumbEllipsis"));
	ellipsis->setText(QStringLiteral("..."));
	ellipsis->setAccessibleName(BreadCrumbsTree::tr("Скрытые элементы пути"));
	ellipsis->setAutoRaise(true);
	ellipsis->setFocusPolicy(Qt::NoFocus);
	ellipsis->setToolTip(BreadCrumbsTree::tr("Скрытые элементы пути"));
	ellipsis->hide();
	QObject::connect(ellipsis, &QToolButton::clicked, q, [this] {
		showHiddenCrumbsMenu();
	});

	for (int i = 0; i < crumbs.size(); i++) {
		const auto& crumb = crumbs.at(i);
		const bool current = i == crumbs.size() - 1;

		if (i == 1) {
			layout->addWidget(ellipsis, 0);
		}

		QWidget* separator = nullptr;
		if (i > 0 && !crumbs.at(i - 1).drivesMenu) {
			auto* button = new QToolButton(crumbsHost);
			button->setObjectName(QStringLiteral("BreadCrumbSeparator"));
			button->setText(QStringLiteral("▶"));
			button->setAutoRaise(true);
			button->setFocusPolicy(Qt::NoFocus);
			button->setToolTip(BreadCrumbsTree::tr("Выбрать каталог на этом уровне"));
			const auto parentAddress = crumbs.at(i - 1).address;
			QObject::connect(button, &QToolButton::clicked, q,
				[this, button, parentAddress] {
					showSiblingsMenu(button, parentAddress);
				});
			layout->addWidget(button, 0);
			separator = button;
		}

		QWidget* widget = nullptr;
		if (current) {
			auto* label = makeCurrentLabel(crumb.label, crumb.address, crumbsHost);
			// Метка не растягивается: кнопка выбора должна стоять сразу после
			// последнего каталога, а не в правом краю строки. Свободное место
			// забирает растяжка после кнопки.
			label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
			label->setMinimumWidth(16);
			layout->addWidget(label, 0);
			widget = label;
			currentLabel = label;

			currentPicker = createChildrenPicker(crumbsHost);
			layout->addWidget(currentPicker, 0);
			layout->addStretch(1);
		}
		else if (!crumb.navigable) {
			auto* host = new QLabel(crumb.label, crumbsHost);
			host->setObjectName(QStringLiteral("BreadCrumbHost"));
			host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
			host->setMinimumWidth(0);
			layout->addWidget(host, 0);
			widget = host;
		}
		else if (crumb.drivesMenu) {
			auto* segment = new QToolButton(crumbsHost);
			segment->setObjectName(QStringLiteral("BreadCrumbSegment"));
			segment->setText(crumb.label);
			segment->setAccessibleName(BreadCrumbsTree::tr("Компьютер"));
			segment->setAutoRaise(true);
			segment->setFocusPolicy(Qt::NoFocus);
			segment->setPopupMode(QToolButton::InstantPopup);
			segment->setToolTip(BreadCrumbsTree::tr("Компьютер — выбрать диск"));

			auto* drives = new QMenu(segment);
			const auto rootAddress = crumb.address;
			QObject::connect(drives, &QMenu::aboutToShow, q,
				[this, drives, rootAddress] {
					fillDrivesMenu(drives, rootAddress);
				});
			segment->setMenu(drives);
			layout->addWidget(segment, 0);
			widget = segment;
		}
		else {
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
			widget = segment;
		}

		crumbItems.append(CrumbItem{ separator, widget, crumb.label });
	}

	row->insertWidget(1, crumbsHost, 1);
	crumbsHost->show();
	updateCrumbVisibility();
}

void BreadCrumbsTree::Private::updateCrumbVisibility() {
	if (!q || !ellipsis || updatingVisibility) {
		return;
	}
	const QScopedValueRollback<bool> guard(updatingVisibility, true);

	// Прошлый проход мог сократить имена: до нового расчёта возвращаем их
	// целиком, иначе сокращение накапливалось бы без нужды.
	for (const auto& item : crumbItems) {
		if (!item.widget || item.widget == currentLabel || item.fullText.isEmpty()) {
			continue;
		}
		if (auto* button = qobject_cast<QToolButton*>(item.widget)) {
			button->setText(item.fullText);
		}
		else if (auto* label = qobject_cast<QLabel*>(item.widget)) {
			label->setText(item.fullText);
		}
	}

	for (const auto& item : crumbItems) {
		if (item.separator) {
			item.separator->show();
		}
		if (item.widget) {
			item.widget->show();
		}
	}
	ellipsis->hide();
	hiddenStart = 1;

	if (crumbItems.isEmpty()) {
		return;
	}

	const int editWidth = editButton ? editButton->sizeHint().width() : 0;
	const int pickerWidth = currentPicker ? currentPicker->sizeHint().width() : 0;
	const int available = qMax(0, q->width() - editWidth - pickerWidth);

	// Метка не растягивается: ограничиваем её ширину остатком строки, чтобы
	// длинный путь усекался, а кнопка выбора оставалась сразу за ним.
	const auto limitCurrentLabel = [this, editWidth] {
		if (!currentLabel) {
			return;
		}

		int used = 0;
		for (const auto& item : crumbItems) {
			if (item.widget == currentLabel) {
				continue;
			}
			if (item.separator && item.separator->isVisible()) {
				used += item.separator->sizeHint().width();
			}
			if (item.widget && item.widget->isVisible()) {
				used += item.widget->sizeHint().width();
			}
		}
		if (ellipsis && ellipsis->isVisible()) {
			used += ellipsis->sizeHint().width();
		}
		currentLabel->setMaximumWidth(qMax(16, q->width() - editWidth - used));
	};

	// Суммарная ширина строки с учётом видимых элементов и «...».
	const auto rowWidth = [this] {
		int width = 0;
		for (const auto& item : crumbItems) {
			if (item.separator && item.separator->isVisible()) {
				width += item.separator->sizeHint().width();
			}
			if (item.widget && item.widget->isVisible()) {
				width += item.widget->sizeHint().width();
			}
		}
		if (ellipsis && ellipsis->isVisible()) {
			width += ellipsis->sizeHint().width();
		}
		return width;
	};

	// Этап 1: сокращение имён по правому краю. Это первый способ уложить
	// путь в строку: части пути остаются на месте и остаются узнаваемыми.
	// Кандидаты — только имена длиннее kCrumbElideLimit символов; по мере
	// нехватки места сокращение углубляется до kCrumbElideFloor.
	const auto elideLongNames = [this](int maxChars) {
		const QFontMetrics metrics = q->fontMetrics();
		const int suffixWidth = metrics.horizontalAdvance(QStringLiteral("…"));
		for (const auto& item : crumbItems) {
			if (!item.widget || item.widget == currentLabel) {
				continue;
			}
			if (item.fullText.size() <= kCrumbElideLimit) {
				continue;
			}

			const int budget = metrics.horizontalAdvance(
				item.fullText.left(maxChars)) + suffixWidth;
			const QString text = metrics.elidedText(item.fullText,
				Qt::ElideRight, budget);
			if (auto* button = qobject_cast<QToolButton*>(item.widget)) {
				button->setText(text);
			}
			else if (auto* label = qobject_cast<QLabel*>(item.widget)) {
				label->setText(text);
			}
		}
	};

	// Весь путь укладывается в строку — сокращать нечего.
	int totalWidth = rowWidth();
	if (totalWidth <= available) {
		limitCurrentLabel();
		return;
	}

	// Этап 2: имена целы, но строке тесно — длинные имена сокращаются.
	for (int maxChars = kCrumbElideLimit; maxChars >= kCrumbElideFloor;
		maxChars -= 2) {
		elideLongNames(maxChars);
		totalWidth = rowWidth();
		if (totalWidth <= available) {
			limitCurrentLabel();
			return;
		}
	}

	// Этап 3: имена сокращены, но путь всё ещё не влезает. Скрываем сегменты
	// с начала пути, оставляя глиф компьютера и хвост пути. «...» занимает
	// место скрытых сегментов.
	const int count = crumbItems.size();
	if (count < 2) {
		limitCurrentLabel();
		return;
	}

	const int ellipsisWidth = ellipsis->sizeHint().width();
	int start = count - 1;
	bool fits = false;
	for (int candidate = 2; candidate < count; candidate++) {
		int width = crumbItems.at(0).widget->sizeHint().width() + ellipsisWidth;
		for (int i = candidate; i < count; i++) {
			if (i > candidate && crumbItems.at(i).separator) {
				width += crumbItems.at(i).separator->sizeHint().width();
			}
			width += crumbItems.at(i).widget->sizeHint().width();
		}

		if (width <= available) {
			start = candidate;
			fits = true;
			break;
		}
	}

	if (!fits && count == 2) {
		// Всего два элемента: скрывать нечего, пусть текущий обрезается.
		limitCurrentLabel();
		return;
	}

	hiddenStart = start;
	for (int i = 1; i < count; i++) {
		const bool visible = i >= start;
		if (crumbItems.at(i).separator) {
			crumbItems.at(i).separator->setVisible(visible && i > start);
		}
		if (crumbItems.at(i).widget) {
			crumbItems.at(i).widget->setVisible(visible);
		}
	}

	ellipsis->setVisible(start > 1);
	if (auto* layout = crumbsHost ? crumbsHost->layout() : nullptr) {
		layout->invalidate();
	}
	limitCurrentLabel();
}
void BreadCrumbsTree::Private::showHiddenCrumbsMenu() {
	if (!ellipsis || hiddenStart <= 1) {
		return;
	}

	QMenu menu(q);
	for (int i = 1; i < hiddenStart && i < crumbs.size(); i++) {
		const auto& crumb = crumbs.at(i);
		auto* action = menu.addAction(crumb.label);
		action->setEnabled(crumb.navigable);
		const auto target = crumb.address;
		QObject::connect(action, &QAction::triggered, q, [this, target] {
			emit q->addressActivated(target);
		});
	}

	if (!menu.isEmpty()) {
		menu.exec(ellipsis->mapToGlobal(QPoint(0, ellipsis->height())));
	}
}

BreadCrumbsTree::BreadCrumbsTree(DirectoryExplorerService* service, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this, service)) {
	setObjectName(QStringLiteral("BreadCrumbsTree"));
	setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	setMinimumWidth(0);
	d->createUi();
}

BreadCrumbsTree::~BreadCrumbsTree() = default;

void BreadCrumbsTree::resizeEvent(QResizeEvent* event) {
	QWidget::resizeEvent(event);
	d->updateCrumbVisibility();
}

void BreadCrumbsTree::showEvent(QShowEvent* event) {
	QWidget::showEvent(event);
	d->updateCrumbVisibility();
}

void BreadCrumbsTree::setAddress(const DirectoryAddress& address) {
	if (const auto key = driveKey(address)) {
		d->drivePaths.insert(*key, address);
	}

	d->address = address;
	// Переход в каталог снимает адрес поиска.
	d->sourceAddress.clear();
	d->rebuildCrumbs();
}

DirectoryAddress BreadCrumbsTree::address() const {
	return d->address;
}

void BreadCrumbsTree::setSourceAddress(const QString& payload) {
	d->sourceAddress = payload;
}

void BreadCrumbsTree::clearSourceAddress() {
	d->sourceAddress.clear();
}

QString BreadCrumbsTree::sourceAddress() const {
	return d->sourceAddress;
}

QString BreadCrumbsTree::sourceName() const {
	return d->sourceAddress.isEmpty() ? d->address.schemeName()
		: QString::fromLatin1(DirectorySearchAddress::kScheme);
}

QString BreadCrumbsTree::pathText() const {
	// Адрес поиска вводится целиком (`каталог?pattern=...&параметры`): источник
	// выбирается комбобоксом, поэтому префикс не пишется.
	if (!d->sourceAddress.isEmpty()) {
		return d->sourceAddress;
	}

	// Префикс подсистемы в строке не пишется: он выбирается комбобоксом.
	const auto full = d->address.toString();
	const int separator = full.indexOf(QStringLiteral("://"));
	const QString rest = separator >= 0 ? full.mid(separator + 3) : full;
	if (d->address.schemeName() == QLatin1String("file")
		&& rest.startsWith(QLatin1Char('/'))) {
		return rest.mid(1);
	}

	return rest;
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
			// Режим правки не завершается сам: иначе нельзя ни выбрать
			// источник в комбобоксе, ни перейти к другому полю. Выход — Enter,
			// галочка «применить адрес» или Escape.
			break;
		default:
			break;
		}
	}

	return QWidget::eventFilter(watched, event);
}
