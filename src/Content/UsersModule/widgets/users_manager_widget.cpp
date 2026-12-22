#include "Content/UsersModule/widgets/users_manager_widget.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/models/user_view.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/CollabModule/services/collab_host_service.h"

#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

class UsersManagerWidget::Private {
public:
	UsersRegistryService* registry = nullptr;
	UsersService* users = nullptr;
	CollabNamesService* names = nullptr;
	CollabHostService* host = nullptr;
	QTableWidget* table = nullptr;
	QTableWidget* aliases = nullptr;
	QTableWidget* access = nullptr;
	QWidget* aliasesBox = nullptr;
	QWidget* accessPage = nullptr;
	QTabWidget* tabs = nullptr;
	QLabel* aliasesHint = nullptr;
	QLabel* accessHint = nullptr;
};

UsersManagerWidget::UsersManagerWidget(UsersRegistryService* registry,
	UsersService* users, CollabNamesService* names, CollabHostService* host,
	QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->registry = registry;
	d->users = users;
	d->names = names;
	d->host = host;
	auto* layout = new QVBoxLayout(this);
	auto* hint = new QLabel(QStringLiteral(
		"Локальные пользователи этой машины. Профиль можно удалить; "
		"восстановление — по секретной фразе."), this);
	hint->setWordWrap(true);
	layout->addWidget(hint);

	d->tabs = new QTabWidget(this);
	auto* usersPage = new QWidget(d->tabs);
	auto* usersLayout = new QVBoxLayout(usersPage);
	usersLayout->setContentsMargins(0, 0, 0, 0);
	d->table = new QTableWidget(usersPage);
	d->table->setColumnCount(5);
	d->table->setHorizontalHeaderLabels({ QStringLiteral("Логин"),
		QStringLiteral("Имя"), QStringLiteral("ID"),
		QStringLiteral("Создан"), QStringLiteral("Последний вход") });
	d->table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	d->table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->setSelectionMode(QAbstractItemView::SingleSelection);
	d->table->verticalHeader()->setVisible(false);
	usersLayout->addWidget(d->table, 1);

	auto* actions = new QHBoxLayout();
	auto* add = new QPushButton(QStringLiteral("＋"), usersPage);
	add->setToolTip(QStringLiteral("Зарегистрировать пользователя"));
	add->setAccessibleName(QStringLiteral("Зарегистрировать"));
	auto* restore = new QPushButton(QStringLiteral("🔑 Восстановить по фразе"), usersPage);
	auto* remove = new QPushButton(QStringLiteral("🗑"), usersPage);
	remove->setToolTip(QStringLiteral("Удалить профиль"));
	remove->setAccessibleName(QStringLiteral("Удалить профиль"));
	remove->setObjectName(QStringLiteral("UsersRemoveButton"));
	auto* refreshButton = new QPushButton(QStringLiteral("↻"), usersPage);
	refreshButton->setToolTip(QStringLiteral("Обновить список"));
	refreshButton->setAccessibleName(QStringLiteral("Обновить"));
	actions->addWidget(add);
	actions->addWidget(restore);
	actions->addStretch(1);
	actions->addWidget(refreshButton);
	actions->addWidget(remove);
	usersLayout->addLayout(actions);
	d->tabs->addTab(usersPage, QStringLiteral("Пользователи"));

	connect(add, &QPushButton::clicked, this, &UsersManagerWidget::registerRequested);
	connect(restore, &QPushButton::clicked, this, &UsersManagerWidget::restoreAccount);
	connect(remove, &QPushButton::clicked, this, &UsersManagerWidget::removeSelected);
	connect(refreshButton, &QPushButton::clicked, this, &UsersManagerWidget::refresh);
	auto* aliasesPage = new QWidget(d->tabs);
	d->aliasesBox = aliasesPage;
	auto* aliasLayout = new QVBoxLayout(aliasesPage);
	aliasLayout->setContentsMargins(0, 0, 0, 0);
	d->aliasesHint = new QLabel(aliasesPage);
	d->aliasesHint->setWordWrap(true);
	aliasLayout->addWidget(d->aliasesHint);
	d->aliases = new QTableWidget(aliasesPage);
	d->aliases->setColumnCount(5);
	d->aliases->setHorizontalHeaderLabels({ QStringLiteral("Оригинальное имя"),
		QStringLiteral("Тип"), QStringLiteral("ID"),
		QStringLiteral("Локальное имя"), QStringLiteral("Обновлено") });
	d->aliases->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	d->aliases->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	d->aliases->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	d->aliases->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
	d->aliases->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
	d->aliases->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->aliases->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->aliases->setSelectionMode(QAbstractItemView::SingleSelection);
	d->aliases->verticalHeader()->setVisible(false);
	aliasLayout->addWidget(d->aliases, 1);
	auto* aliasActions = new QHBoxLayout();
	auto* edit = new QPushButton(QStringLiteral("✎"), aliasesPage);
	edit->setToolTip(QStringLiteral("Изменить локальное имя"));
	auto* removeAliasButton = new QPushButton(QStringLiteral("🗑"), aliasesPage);
	removeAliasButton->setToolTip(QStringLiteral("Удалить локальное имя"));
	auto* clear = new QPushButton(QStringLiteral("🧹"), aliasesPage);
	clear->setToolTip(QStringLiteral("Очистить все локальные имена"));
	auto* refreshAliasesButton = new QPushButton(QStringLiteral("↻"), aliasesPage);
	refreshAliasesButton->setToolTip(QStringLiteral("Обновить локальные имена"));
	aliasActions->addWidget(edit);
	aliasActions->addWidget(removeAliasButton);
	aliasActions->addStretch(1);
	aliasActions->addWidget(refreshAliasesButton);
	aliasActions->addWidget(clear);
	aliasLayout->addLayout(aliasActions);
	d->tabs->addTab(aliasesPage, QStringLiteral("Локальные имена"));
	layout->addWidget(d->tabs, 1);
	auto* accessPage = new QWidget(d->tabs);
	d->accessPage = accessPage;
	auto* accessLayout = new QVBoxLayout(accessPage);
	accessLayout->setContentsMargins(0, 0, 0, 0);
	d->accessHint = new QLabel(accessPage);
	d->accessHint->setWordWrap(true);
	accessLayout->addWidget(d->accessHint);
	d->access = new QTableWidget(accessPage);
	d->access->setColumnCount(4);
	d->access->setHorizontalHeaderLabels({ QStringLiteral("Имя"),
		QStringLiteral("Subject"), QStringLiteral("Решение"),
		QStringLiteral("Обновлено") });
	d->access->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	d->access->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	d->access->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	d->access->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
	d->access->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->access->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->access->setSelectionMode(QAbstractItemView::SingleSelection);
	d->access->verticalHeader()->setVisible(false);
	accessLayout->addWidget(d->access, 1);
	auto* accessActions = new QHBoxLayout();
	auto* allow = new QPushButton(QStringLiteral("✓"), accessPage);
	allow->setToolTip(QStringLiteral("Разрешить и пускать сразу в лобби"));
	auto* revoke = new QPushButton(QStringLiteral("↩"), accessPage);
	revoke->setToolTip(QStringLiteral("Отозвать доступ: снова через гостевую"));
	auto* ban = new QPushButton(QStringLiteral("⛔"), accessPage);
	ban->setToolTip(QStringLiteral("Забанить: запретить подключение"));
	auto* accessRefresh = new QPushButton(QStringLiteral("↻"), accessPage);
	accessRefresh->setToolTip(QStringLiteral("Обновить решения доступа"));
	accessActions->addWidget(allow);
	accessActions->addWidget(revoke);
	accessActions->addWidget(ban);
	accessActions->addStretch(1);
	accessActions->addWidget(accessRefresh);
	accessLayout->addLayout(accessActions);
	d->tabs->addTab(accessPage, QStringLiteral("Доступ"));
	connect(allow, &QPushButton::clicked, this,
		[this] { applyAccessDecision(QStringLiteral("approved")); });
	connect(revoke, &QPushButton::clicked, this,
		[this] { applyAccessDecision(QStringLiteral("revoked")); });
	connect(ban, &QPushButton::clicked, this,
		[this] { applyAccessDecision(QStringLiteral("banned")); });
	connect(accessRefresh, &QPushButton::clicked, this,
		&UsersManagerWidget::refreshAccess);
	if (d->host) {
		connect(d->host, &CollabHostService::peerAccessChanged, this,
			&UsersManagerWidget::refreshAccess);
	}
	connect(edit, &QPushButton::clicked, this, &UsersManagerWidget::editAlias);
	connect(removeAliasButton, &QPushButton::clicked, this,
		&UsersManagerWidget::removeAlias);
	connect(clear, &QPushButton::clicked, this, &UsersManagerWidget::clearAliases);
	connect(refreshAliasesButton, &QPushButton::clicked, this,
		&UsersManagerWidget::refreshAliases);
	if (d->names) {
		connect(d->names, &CollabNamesService::aliasesChanged, this,
			&UsersManagerWidget::refreshAliases);
	}
	if (d->users) {
		connect(d->users, &UsersService::loginSuccess, this,
			[this](const UserView&) {
				if (d->names) {
					d->names->reload();
				}
				refreshAliases();
			});
		connect(d->users, &UsersService::loggedOut, this,
			[this] { refreshAliases(); });
	}
	refresh();
}

UsersManagerWidget::~UsersManagerWidget() = default;

void UsersManagerWidget::refresh() {
	if (!d->registry || !d->table) {
		return;
	}
	const auto accounts = d->registry->accounts();
	d->table->setRowCount(accounts.size());
	for (int row = 0; row < accounts.size(); row++) {
		const auto& account = accounts.at(row);
		auto* login = new QTableWidgetItem(account.username);
		login->setData(Qt::UserRole, account.userHash);
		d->table->setItem(row, 0, login);
		d->table->setItem(row, 1, new QTableWidgetItem(
			account.displayName.isEmpty() ? account.username : account.displayName));
		d->table->setItem(row, 2, new QTableWidgetItem(account.userHash.left(12)));
		d->table->setItem(row, 3, new QTableWidgetItem(
			QDateTime::fromSecsSinceEpoch(account.createdAt)
				.toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
		d->table->setItem(row, 4, new QTableWidgetItem(
			QDateTime::fromSecsSinceEpoch(account.lastLogin)
				.toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
	}
	refreshAliases();
	refreshAccess();
}

void UsersManagerWidget::refreshAliases() {
	if (!d->aliases || !d->aliasesBox || !d->aliasesHint) {
		return;
	}
	const bool available = d->names && d->users && d->users->isAuthenticated();
	d->aliasesBox->setEnabled(available);
	d->aliasesHint->setText(available
		? QStringLiteral("Псевдонимы текущего профиля. В сеть они не уходят.")
		: QStringLiteral("Локальные имена доступны после входа в профиль."));
	d->aliases->setRowCount(0);
	if (!available) {
		return;
	}
	const auto records = d->names->aliasRecords();
	d->aliases->setRowCount(records.size());
	for (int row = 0; row < records.size(); row++) {
		const auto& record = records.at(row);
		auto* subject = new QTableWidgetItem(record.canonicalName);
		subject->setData(Qt::UserRole, record.subject);
		d->aliases->setItem(row, 0, subject);
		d->aliases->setItem(row, 1, new QTableWidgetItem(
			record.kind == QStringLiteral("user") ? QStringLiteral("пользователь")
				: QStringLiteral("peer")));
		d->aliases->setItem(row, 2, new QTableWidgetItem(record.target.left(12)));
		d->aliases->setItem(row, 3, new QTableWidgetItem(record.alias));
		d->aliases->setItem(row, 4, new QTableWidgetItem(
			record.updatedAt > 0
				? QDateTime::fromMSecsSinceEpoch(record.updatedAt)
					.toString(QStringLiteral("yyyy-MM-dd HH:mm"))
				: QString()));
	}
}

QString UsersManagerWidget::selectedAliasSubject() const {
	const int row = d->aliases ? d->aliases->currentRow() : -1;
	if (row < 0 || !d->aliases->item(row, 0)) {
		return {};
	}
	return d->aliases->item(row, 0)->data(Qt::UserRole).toString();
}

void UsersManagerWidget::editAlias() {
	if (!d->names || !d->users || !d->users->isAuthenticated()) {
		emit statusMessage(QStringLiteral("Сначала войдите в профиль."), true);
		return;
	}
	const QString subject = selectedAliasSubject();
	if (subject.isEmpty()) {
		emit statusMessage(QStringLiteral("Выберите локальное имя."), true);
		return;
	}
	bool accepted = false;
	const QString current = d->names->alias(subject);
	const QString alias = QInputDialog::getText(this,
		QStringLiteral("Локальное имя"),
		QStringLiteral("Как называть участника:"),
		QLineEdit::Normal, current, &accepted);
	if (!accepted) {
		return;
	}
	QString error;
	if (!d->names->setAlias(subject, alias, &error)) {
		emit statusMessage(QStringLiteral("Имя не сохранено: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Локальное имя сохранено."), false);
	refreshAliases();
}

void UsersManagerWidget::removeAlias() {
	if (!d->names) {
		return;
	}
	const QString subject = selectedAliasSubject();
	if (subject.isEmpty()) {
		emit statusMessage(QStringLiteral("Выберите локальное имя."), true);
		return;
	}
	QString error;
	if (!d->names->removeAlias(subject, &error)) {
		emit statusMessage(QStringLiteral("Имя не удалено: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Локальное имя удалено."), false);
	refreshAliases();
}

void UsersManagerWidget::clearAliases() {
	if (!d->names) {
		return;
	}
	if (QMessageBox::question(this, QStringLiteral("Очистить локальные имена"),
		QStringLiteral("Удалить все локальные псевдонимы текущего профиля?"))
		!= QMessageBox::Yes) {
		return;
	}
	QString error;
	if (!d->names->clearAliases(&error)) {
		emit statusMessage(QStringLiteral("Имена не очищены: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Локальные имена очищены."), false);
	refreshAliases();
}

void UsersManagerWidget::refreshAccess() {
	if (!d->access || !d->accessHint) {
		return;
	}
	const bool available = d->host && d->host->hasLocalServices();
	d->access->setRowCount(0);
	d->accessPage->setEnabled(available);
	d->accessHint->setText(available
		? QStringLiteral("Решения сервера: разрешён вход в лобби, отзыв "
			"доступа или бан подключения.")
		: QStringLiteral("Доступно на сервере, у которого есть комнаты."));
	if (!available) {
		return;
	}
	const auto records = d->host->peerAccessRecords();
	d->access->setRowCount(records.size());
	for (int row = 0; row < records.size(); row++) {
		const auto& record = records.at(row);
		auto* name = new QTableWidgetItem(record.displayName.isEmpty()
			? record.subject : record.displayName);
		name->setData(Qt::UserRole, record.subject);
		d->access->setItem(row, 0, name);
		d->access->setItem(row, 1, new QTableWidgetItem(record.subject));
		const QString decision = record.decision == QStringLiteral("approved")
			? QStringLiteral("разрешён")
			: record.decision == QStringLiteral("banned")
				? QStringLiteral("забанен") : QStringLiteral("отозван");
		d->access->setItem(row, 2, new QTableWidgetItem(decision));
		d->access->setItem(row, 3, new QTableWidgetItem(
			QDateTime::fromMSecsSinceEpoch(record.updatedAt)
				.toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
	}
}

QString UsersManagerWidget::selectedAccessSubject() const {
	const int row = d->access ? d->access->currentRow() : -1;
	if (row < 0 || !d->access->item(row, 0)) {
		return {};
	}
	return d->access->item(row, 0)->data(Qt::UserRole).toString();
}

void UsersManagerWidget::applyAccessDecision(const QString& decision) {
	if (!d->host) {
		return;
	}
	const QString subject = selectedAccessSubject();
	if (subject.isEmpty()) {
		emit statusMessage(QStringLiteral("Выберите пользователя."), true);
		return;
	}
	QString error;
	if (!d->host->setPeerAccessDecision(subject, decision, &error)) {
		emit statusMessage(QStringLiteral("Доступ не изменён: %1").arg(error),
			true);
		return;
	}
	emit statusMessage(QStringLiteral("Решение доступа сохранено."), false);
	refreshAccess();
}

QString UsersManagerWidget::selectedHash() const {
	const int row = d->table ? d->table->currentRow() : -1;
	if (row < 0 || !d->table->item(row, 0)) {
		return {};
	}
	return d->table->item(row, 0)->data(Qt::UserRole).toString();
}

void UsersManagerWidget::removeSelected() {
	const QString hash = selectedHash();
	if (hash.isEmpty()) {
		emit statusMessage(QStringLiteral("Выберите пользователя."), true);
		return;
	}
	if (QMessageBox::question(this, QStringLiteral("Удалить профиль"),
		QStringLiteral("Удалить профиль и все его данные? Восстановить можно "
			"только по секретной фразе.")) != QMessageBox::Yes) {
		return;
	}
	if (d->users && d->users->currentUserHash() == hash) {
		d->users->logout();
	}
	QString error;
	if (!d->registry->deleteAccount(hash, &error)) {
		emit statusMessage(QStringLiteral("Профиль не удалён: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Профиль удалён."), false);
	refresh();
}

void UsersManagerWidget::restoreAccount() {
	QDialog dialog(this);
	dialog.setWindowTitle(QStringLiteral("Восстановление по фразе"));
	auto* layout = new QVBoxLayout(&dialog);
	auto* hint = new QLabel(QStringLiteral(
		"Введите секретную фразу, новый логин и новый пароль. "
		"Профиль будет создан заново."), &dialog);
	hint->setWordWrap(true);
	layout->addWidget(hint);
	auto* form = new QFormLayout();
	auto* seed = new QPlainTextEdit(&dialog);
	seed->setPlaceholderText(QStringLiteral("Слова через пробел"));
	seed->setMinimumHeight(90);
	auto* login = new QLineEdit(&dialog);
	auto* password = new QLineEdit(&dialog);
	password->setEchoMode(QLineEdit::Password);
	form->addRow(QStringLiteral("Фраза:"), seed);
	form->addRow(QStringLiteral("Логин:"), login);
	form->addRow(QStringLiteral("Пароль:"), password);
	layout->addLayout(form);
	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok
		| QDialogButtonBox::Cancel, &dialog);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}
	const QStringList words = seed->toPlainText().split(
		QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
	QString error;
	if (!d->registry->restoreFromSeed(words, password->text(),
		login->text().trimmed())) {
		emit statusMessage(QStringLiteral("Восстановление не удалось: %1")
			.arg(d->registry->lastError()), true);
		return;
	}
	emit statusMessage(QStringLiteral("Профиль восстановлен."), false);
	refresh();
}
