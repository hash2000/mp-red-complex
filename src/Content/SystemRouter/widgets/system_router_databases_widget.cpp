#include "Content/SystemRouter/widgets/system_router_databases_widget.h"
#include "Content/SystemRouter/data_providers/system_router_db.h"
#include "Content/DatabaseModule/models/database_info.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/BaseWidgets/widgets/glyph_tool_button.h"
#include "Libs/Resources/resources.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QStyle>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVariant>

namespace {

/// Диалог имени и области хранения новой базы. Произвольный путь не задаётся:
/// файл всегда получает имя <имя>.db в общем или в личном каталоге data.
class DatabaseNameDialog final : public QDialog {
public:
	DatabaseNameDialog(const QString& title, const QString& initialName,
		bool allowPersonal, bool defaultPersonal, QWidget* parent = nullptr)
		: QDialog(parent) {
		setObjectName(QStringLiteral("SystemRouterDatabaseDialog"));
		setWindowTitle(title);
		setModal(true);

		auto* layout = new QVBoxLayout(this);

		auto* form = new QFormLayout();
		nameEdit = new QLineEdit(initialName, this);
		nameEdit->setObjectName(QStringLiteral("SystemRouterDatabaseName"));
		nameEdit->setPlaceholderText(tr("например, router_2"));
		form->addRow(tr("Имя базы:"), nameEdit);
		layout->addLayout(form);

		sharedRadio = new QRadioButton(
			tr("Общая — незашифрованная, в общем каталоге data"), this);
		sharedRadio->setObjectName(QStringLiteral("SystemRouterDatabaseScopeShared"));
		sharedRadio->setChecked(!defaultPersonal || !allowPersonal);
		layout->addWidget(sharedRadio);

		personalRadio = new QRadioButton(
			tr("Личная — зашифрованная, в каталоге пользователя"), this);
		personalRadio->setObjectName(QStringLiteral("SystemRouterDatabaseScopePersonal"));
		personalRadio->setChecked(allowPersonal && defaultPersonal);
		personalRadio->setVisible(allowPersonal);
		layout->addWidget(personalRadio);

		auto* hint = new QLabel(allowPersonal
			? tr("Общую базу увидят все пользователи. Персональная база шифруется ключом "
				"текущего пользователя. Имя файла — <имя>.db.")
			: tr("До входа пользователя создаются только общие незашифрованные базы "
				"в общем каталоге data. Личные базы доступны после входа."), this);
		hint->setWordWrap(true);
		hint->setObjectName(QStringLiteral("SystemRouterDatabasesHint"));
		layout->addWidget(hint);

		auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
			this);
		buttons->setObjectName(QStringLiteral("SystemRouterDatabaseButtons"));
		layout->addWidget(buttons);

		connect(buttons, &QDialogButtonBox::accepted, this, [this] {
			if (nameEdit->text().trimmed().isEmpty()) {
				QMessageBox::warning(this, windowTitle(), tr("Введите имя базы"));
				return;
			}
			accept();
		});
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	}

	QString name() const {
		return nameEdit->text().trimmed();
	}

	bool isShared() const {
		return !personalRadio || !personalRadio->isChecked();
	}

private:
	QLineEdit* nameEdit = nullptr;
	QRadioButton* sharedRadio = nullptr;
	QRadioButton* personalRadio = nullptr;
};

} // namespace

class SystemRouterDatabasesWidget::Private {
public:
	explicit Private(SystemRouterDatabasesWidget* parent)
		: q(parent) {
	}

	static QString tr(const char* text) {
		return SystemRouterDatabasesWidget::tr(text);
	}

	SystemRouterDatabasesWidget* q = nullptr;
	DatabasesService* databases = nullptr;

	QTreeWidget* list = nullptr;
	QLabel* statusLabel = nullptr;
	GlyphToolButton* createButton = nullptr;
	GlyphToolButton* copyButton = nullptr;
	GlyphToolButton* deleteButton = nullptr;
	GlyphToolButton* refreshButton = nullptr;
	QString lastSelected;

	void buildUi();
	void reload();
	void updateDetails();
	void updateButtons();
	void setStatus(const QString& message, const QString& state);

	QString selectedName() const {
		const auto* item = list ? list->currentItem() : nullptr;
		return item ? item->data(0, Qt::UserRole).toString() : QString();
	}

	bool selectedIsDefault() const {
		const auto* item = list ? list->currentItem() : nullptr;
		return item && item->data(0, Qt::UserRole + 1).toBool();
	}
};

void SystemRouterDatabasesWidget::Private::setStatus(const QString& message,
	const QString& state) {
	if (!statusLabel) {
		return;
	}

	statusLabel->setText(message);
	statusLabel->setProperty("state", state);
	statusLabel->style()->unpolish(statusLabel);
	statusLabel->style()->polish(statusLabel);
	emit q->statusChanged(message, state == QStringLiteral("error"));
}

void SystemRouterDatabasesWidget::Private::buildUi() {
	auto* layout = new QVBoxLayout(q);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(8);

	auto* title = new QLabel(tr("Базы маршрутизации (тип system_router)"), q);
	title->setObjectName(QStringLiteral("SystemRouterDatabasesTitle"));
	auto font = title->font();
	font.setBold(true);
	title->setFont(font);
	layout->addWidget(title);

	if (databases) {
		if (const auto type = databases->databaseType(
			QString::fromLatin1(SystemRouterDb::kType)); type && !type->description.isEmpty()) {
			auto* description = new QLabel(type->description, q);
			description->setObjectName(QStringLiteral("SystemRouterDatabasesTypeDescription"));
			description->setWordWrap(true);
			layout->addWidget(description);
		}
	}

	list = new QTreeWidget(q);
	list->setObjectName(QStringLiteral("SystemRouterDatabasesList"));
	list->setColumnCount(3);
	list->setHeaderLabels({ tr("База"), tr("Файл"), tr("Состояние") });
	list->setRootIsDecorated(false);
	list->setUniformRowHeights(true);
	list->setSelectionMode(QAbstractItemView::SingleSelection);
	list->setSelectionBehavior(QAbstractItemView::SelectRows);
	list->setEditTriggers(QAbstractItemView::NoEditTriggers);
	list->header()->setStretchLastSection(false);
	list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
	list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	layout->addWidget(list, 1);

	auto* buttons = new QHBoxLayout();
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->setSpacing(6);

	createButton = new GlyphToolButton(QStringLiteral("＋"),
		tr("Создать новую пустую базу со схемой system_router"), q,
		"SystemRouterDatabasesCreate");
	buttons->addWidget(createButton);

	copyButton = new GlyphToolButton(QStringLiteral("⧉"),
		tr("Создать копию выбранной базы вместе с данными"), q,
		"SystemRouterDatabasesCopy");
	buttons->addWidget(copyButton);

	deleteButton = new GlyphToolButton(QString::fromUtf8("🗑"),
		tr("Удалить выбранную базу из списка и с диска"), q,
		"SystemRouterDatabasesDelete");
	buttons->addWidget(deleteButton);

	buttons->addStretch(1);
	refreshButton = new GlyphToolButton(QStringLiteral("⟳"),
		tr("Обновить список баз"), q, "SystemRouterDatabasesRefresh");
	buttons->addWidget(refreshButton);
	layout->addLayout(buttons);

	statusLabel = new QLabel(q);
	statusLabel->setObjectName(QStringLiteral("SystemRouterDatabasesStatus"));
	statusLabel->setWordWrap(true);
	statusLabel->setProperty("state", QString());
	layout->addWidget(statusLabel);

	QObject::connect(createButton, &GlyphToolButton::clicked, q,
		&SystemRouterDatabasesWidget::createDatabase);
	QObject::connect(copyButton, &GlyphToolButton::clicked, q,
		&SystemRouterDatabasesWidget::copySelectedDatabase);
	QObject::connect(deleteButton, &GlyphToolButton::clicked, q,
		&SystemRouterDatabasesWidget::deleteSelectedDatabase);
	QObject::connect(refreshButton, &GlyphToolButton::clicked, q,
		&SystemRouterDatabasesWidget::refresh);
	QObject::connect(list, &QTreeWidget::currentItemChanged, q,
		[this](QTreeWidgetItem* current, QTreeWidgetItem*) {
			updateDetails();
			const auto name = current ? current->data(0, Qt::UserRole).toString() : QString();
			if (!name.isEmpty() && name != lastSelected) {
				lastSelected = name;
				emit q->databaseSelected(name);
			}
		});
}

void SystemRouterDatabasesWidget::Private::reload() {
	if (!list) {
		return;
	}

	const auto previous = selectedName().isEmpty() ? lastSelected : selectedName();
	const auto items = databases
		? databases->databases(QString::fromLatin1(SystemRouterDb::kType))
		: QList<DatabaseInfo>();

	const QSignalBlocker blocker(list);
	list->clear();
	for (const auto& info : items) {
		auto* item = new QTreeWidgetItem(list);
		item->setData(0, Qt::UserRole, info.name);
		item->setData(0, Qt::UserRole + 1, info.isDefault);
		auto title = info.isDefault
			? tr("%1 (по умолчанию)").arg(info.name)
			: info.name;
		if (info.encrypted) {
			title = tr("%1 🔒").arg(title);
		}
		item->setText(0, title);
		item->setToolTip(0, info.shared ? tr("Общая база") : tr("Личная база"));
		item->setText(1, QDir::toNativeSeparators(info.resolvedPath));
		item->setToolTip(1, info.resolvedPath);
		const auto state = !info.fileExists
			? tr("файл ещё не создан")
			: QLocale().formattedDataSize(info.fileSize);
		item->setText(2, state);
		if (info.isDefault) {
			item->setForeground(0, q->palette().brush(QPalette::Disabled, QPalette::Text));
		}
	}

	QTreeWidgetItem* selected = nullptr;
	for (int row = 0; row < list->topLevelItemCount(); row++) {
		auto* item = list->topLevelItem(row);
		if (item->data(0, Qt::UserRole).toString() == previous) {
			selected = item;
			break;
		}
	}
	if (!selected && list->topLevelItemCount() > 0) {
		selected = list->topLevelItem(0);
	}
	if (selected) {
		list->setCurrentItem(selected);
	}

	updateDetails();
	updateButtons();

	if (items.isEmpty()) {
		setStatus(tr("Базы типа system_router не найдены"), QString());
	}
}

void SystemRouterDatabasesWidget::Private::updateDetails() {
	updateButtons();
}

void SystemRouterDatabasesWidget::Private::updateButtons() {
	const bool available = databases != nullptr;
	const bool hasSelection = !selectedName().isEmpty();
	const bool deletable = hasSelection && !selectedIsDefault();

	if (createButton) {
		createButton->setEnabled(available);
	}
	if (copyButton) {
		copyButton->setEnabled(available && hasSelection);
	}
	if (deleteButton) {
		deleteButton->setEnabled(available && deletable);
	}
	if (refreshButton) {
		refreshButton->setEnabled(available);
	}
}

SystemRouterDatabasesWidget::SystemRouterDatabasesWidget(DatabasesService* databases,
	QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->databases = databases;
	setObjectName(QStringLiteral("SystemRouterDatabasesWidget"));
	d->buildUi();

	if (d->databases) {
		connect(d->databases, &DatabasesService::databasesChanged, this,
			&SystemRouterDatabasesWidget::refresh);
	}

	d->reload();
	d->setStatus(tr("Выберите базу или создайте новую"), QString());
}

SystemRouterDatabasesWidget::~SystemRouterDatabasesWidget() = default;

DatabasesService* SystemRouterDatabasesWidget::databasesService() const {
	return d->databases;
}

QString SystemRouterDatabasesWidget::selectedDatabase() const {
	return d->selectedName();
}

bool SystemRouterDatabasesWidget::selectDatabase(const QString& name) {
	if (!d->list || name.isEmpty()) {
		return false;
	}

	for (int row = 0; row < d->list->topLevelItemCount(); row++) {
		auto* item = d->list->topLevelItem(row);
		if (item->data(0, Qt::UserRole).toString() == name) {
			d->list->setCurrentItem(item);
			return true;
		}
	}

	return false;
}

void SystemRouterDatabasesWidget::refresh() {
	d->reload();
}

void SystemRouterDatabasesWidget::createDatabase() {
	if (!d->databases) {
		d->setStatus(tr("Сервис баз данных недоступен"), QStringLiteral("error"));
		return;
	}

	const bool allowPersonal = d->databases->resources()
		&& d->databases->resources()->allowsEncryptedStores();
	DatabaseNameDialog dialog(tr("Новая база маршрутизации"), QString(), allowPersonal,
		/*defaultPersonal*/ false, this);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

	const bool shared = dialog.isShared();
	QString error;
	if (!d->databases->createDatabase(dialog.name(),
		QString::fromLatin1(SystemRouterDb::kType), {}, &error,
		!shared, shared)) {
		d->setStatus(error, QStringLiteral("error"));
		emit errorOccurred(error);
		return;
	}

	refresh();
	selectDatabase(dialog.name().trimmed().toLower());
	d->setStatus(tr("База «%1» создана").arg(dialog.name()), QStringLiteral("success"));
}

void SystemRouterDatabasesWidget::copySelectedDatabase() {
	const auto source = d->selectedName();
	if (!d->databases || source.isEmpty()) {
		d->setStatus(tr("Сначала выберите базу"), QStringLiteral("error"));
		return;
	}

	const bool allowPersonal = d->databases->resources()
		&& d->databases->resources()->allowsEncryptedStores();
	const auto sourceInfo = d->databases->database(source);
	const bool defaultPersonal = allowPersonal && sourceInfo && !sourceInfo->shared;
	DatabaseNameDialog dialog(tr("Копия базы маршрутизации"), source + QStringLiteral("_copy"),
		allowPersonal, defaultPersonal, this);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

	const bool shared = dialog.isShared();
	QString error;
	if (!d->databases->copyDatabase(source, dialog.name(), {}, &error,
		!shared, shared)) {
		d->setStatus(error, QStringLiteral("error"));
		emit errorOccurred(error);
		return;
	}

	refresh();
	selectDatabase(dialog.name().trimmed().toLower());
	d->setStatus(tr("Создана копия базы «%1»: «%2»").arg(source, dialog.name()),
		QStringLiteral("success"));
}

void SystemRouterDatabasesWidget::deleteSelectedDatabase() {
	const auto name = d->selectedName();
	if (!d->databases || name.isEmpty()) {
		d->setStatus(tr("Сначала выберите базу"), QStringLiteral("error"));
		return;
	}
	if (d->selectedIsDefault()) {
		d->setStatus(tr("База по умолчанию не может быть удалена"), QStringLiteral("error"));
		return;
	}

	const auto info = d->databases->database(name);
	const auto path = info ? QDir::toNativeSeparators(info->resolvedPath) : QString();
	const auto answer = QMessageBox::warning(this, tr("Удаление базы маршрутизации"),
		tr("Удалить базу «%1»?\n\nФайл базы будет удалён:\n%2").arg(name, path),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	if (answer != QMessageBox::Yes) {
		return;
	}

	QString error;
	if (!d->databases->removeDatabase(name, /*removeFile*/ true, &error)) {
		d->setStatus(error, QStringLiteral("error"));
		emit errorOccurred(error);
		return;
	}

	refresh();
	d->setStatus(tr("База «%1» удалена").arg(name), QStringLiteral("success"));
}
