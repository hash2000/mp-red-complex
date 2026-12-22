#include "Content/UsersModule/widgets/user_widget.h"
#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/models/user_view.h"
#include "Content/UsersModule/models/user.h"

#include <QClipboard>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

class UserWidget::Private {
public:
	explicit Private(UserWidget* parent)
		: q(parent) {
	}

	UserWidget* q = nullptr;
	UsersService* usersService = nullptr;

	QLabel* avatar = nullptr;
	QLabel* nameLabel = nullptr;
	QLabel* statusLabel = nullptr;
	QPushButton* loginButton = nullptr;
	QPushButton* logoutButton = nullptr;

	QLabel* userHash = nullptr;
	QLabel* peerId = nullptr;
	QLabel* signKey = nullptr;
	QLabel* boxKey = nullptr;
	QFrame* detailsFrame = nullptr;
	QPlainTextEdit* identityJson = nullptr;
	QWidget* actionsWidget = nullptr;
	QListWidget* accounts = nullptr;

	QPushButton* copyPeerButton = nullptr;
	QPushButton* copyCardButton = nullptr;
};

UserWidget::UserWidget(UsersService* usersService, QWidget* parent)
	: QFrame(parent)
	, d(std::make_unique<Private>(this)) {
	d->usersService = usersService;
	setObjectName(QStringLiteral("UserWidget"));
	setFrameStyle(QFrame::StyledPanel | QFrame::Plain);
	setLineWidth(1);

	setupLayout();
	refresh();

	if (d->usersService) {
		connect(d->usersService, &UsersService::loginSuccess, this,
			[this](const UserView&) { refresh(); });
		connect(d->usersService, &UsersService::loggedOut, this,
			[this] { refresh(); });
	}
}

UserWidget::~UserWidget() = default;

void UserWidget::setupLayout() {
	auto* mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(12, 12, 12, 12);
	mainLayout->setSpacing(10);

	auto* header = new QFrame(this);
	header->setObjectName(QStringLiteral("UserHeader"));
	auto* headerLayout = new QHBoxLayout(header);
	headerLayout->setContentsMargins(8, 8, 8, 8);
	headerLayout->setSpacing(10);

	d->avatar = new QLabel(header);
	d->avatar->setObjectName(QStringLiteral("UserAvatar"));
	d->avatar->setFixedSize(56, 56);
	d->avatar->setAlignment(Qt::AlignCenter);
	headerLayout->addWidget(d->avatar);

	auto* identityLayout = new QVBoxLayout();
	identityLayout->setSpacing(2);
	d->nameLabel = new QLabel(header);
	d->nameLabel->setObjectName(QStringLiteral("UserDisplayName"));
	identityLayout->addWidget(d->nameLabel);

	d->statusLabel = new QLabel(header);
	d->statusLabel->setObjectName(QStringLiteral("UserStatus"));
	identityLayout->addWidget(d->statusLabel);

	headerLayout->addLayout(identityLayout, 1);

	d->loginButton = new QPushButton(QStringLiteral("Войти"), header);
	d->loginButton->setObjectName(QStringLiteral("AuthSecondaryButton"));
	headerLayout->addWidget(d->loginButton);

	d->logoutButton = new QPushButton(QStringLiteral("Выйти"), header);
	d->logoutButton->setObjectName(QStringLiteral("AuthNeutralButton"));
	headerLayout->addWidget(d->logoutButton);

	mainLayout->addWidget(header);

	d->detailsFrame = new QFrame(this);
	d->detailsFrame->setObjectName(QStringLiteral("UserSection"));
	auto* details = d->detailsFrame;
	auto* form = new QFormLayout(details);
	form->setContentsMargins(8, 8, 8, 8);
	form->setLabelAlignment(Qt::AlignRight);

	d->userHash = new QLabel(details);
	d->userHash->setObjectName(QStringLiteral("UserId"));
	d->userHash->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d->userHash->setWordWrap(true);
	form->addRow(QStringLiteral("User hash:"), d->userHash);

	d->peerId = new QLabel(details);
	d->peerId->setObjectName(QStringLiteral("UserId"));
	d->peerId->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d->peerId->setWordWrap(true);
	form->addRow(QStringLiteral("Peer id:"), d->peerId);

	d->signKey = new QLabel(details);
	d->signKey->setObjectName(QStringLiteral("UserKey"));
	d->signKey->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d->signKey->setWordWrap(true);
	form->addRow(QStringLiteral("Sign key:"), d->signKey);

	d->boxKey = new QLabel(details);
	d->boxKey->setObjectName(QStringLiteral("UserKey"));
	d->boxKey->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d->boxKey->setWordWrap(true);
	form->addRow(QStringLiteral("Box key:"), d->boxKey);

	mainLayout->addWidget(details);

	d->identityJson = new QPlainTextEdit(this);
	d->identityJson->setObjectName(QStringLiteral("UserIdentityJson"));
	d->identityJson->setReadOnly(true);
	d->identityJson->setMinimumHeight(80);
	d->identityJson->setPlaceholderText(QStringLiteral("Публичная карточка идентичности"));
	mainLayout->addWidget(d->identityJson);

	d->actionsWidget = new QWidget(this);
	auto* actions = new QHBoxLayout(d->actionsWidget);
	actions->setContentsMargins(0, 0, 0, 0);
	d->copyPeerButton = new QPushButton(QStringLiteral("Копировать peerId"), d->actionsWidget);
	d->copyPeerButton->setObjectName(QStringLiteral("AuthSecondaryButton"));
	d->copyCardButton = new QPushButton(QStringLiteral("Копировать карточку"), d->actionsWidget);
	d->copyCardButton->setObjectName(QStringLiteral("AuthSecondaryButton"));
	actions->addWidget(d->copyPeerButton);
	actions->addWidget(d->copyCardButton);
	actions->addStretch();
	mainLayout->addWidget(d->actionsWidget);

	auto* accountsLabel = new QLabel(QStringLiteral("Учётные записи на этой машине"), this);
	accountsLabel->setObjectName(QStringLiteral("UserSectionTitle"));
	mainLayout->addWidget(accountsLabel);

	d->accounts = new QListWidget(this);
	d->accounts->setObjectName(QStringLiteral("UserAccounts"));
	d->accounts->setMaximumHeight(120);
	mainLayout->addWidget(d->accounts);

	mainLayout->addStretch();

	connect(d->loginButton, &QPushButton::clicked, this, &UserWidget::loginRequested);
	connect(d->logoutButton, &QPushButton::clicked, this, [this] {
		if (d->usersService) {
			d->usersService->logout();
		}
		emit logoutRequested();
	});
	connect(d->copyPeerButton, &QPushButton::clicked, this, [this] {
		if (auto* clipboard = QGuiApplication::clipboard()) {
			clipboard->setText(d->peerId->text());
		}
	});
	connect(d->copyCardButton, &QPushButton::clicked, this, [this] {
		if (auto* clipboard = QGuiApplication::clipboard()) {
			clipboard->setText(d->identityJson->toPlainText());
		}
	});
}

void UserWidget::refresh() {
	const auto view = d->usersService ? d->usersService->currentUser() : nullptr;
	const bool authenticated = view && view->data;

	d->loginButton->setVisible(!authenticated);
	d->logoutButton->setVisible(authenticated);
	d->detailsFrame->setVisible(authenticated);
	d->identityJson->setVisible(authenticated);
	d->actionsWidget->setVisible(authenticated);

	if (!authenticated) {
		d->avatar->setText(QStringLiteral("👤"));
		d->nameLabel->setText(QStringLiteral("Гость"));
		d->statusLabel->setText(QStringLiteral("Вход не выполнен"));
		d->userHash->clear();
		d->peerId->clear();
		d->signKey->clear();
		d->boxKey->clear();
		d->identityJson->clear();
	}
	else {
		const auto name = view->data->displayName.isEmpty()
			? view->data->loginHash
			: view->data->displayName;
		d->avatar->setText(name.isEmpty() ? QStringLiteral("👤") : name.left(1).toUpper());
		d->nameLabel->setText(name);
		d->statusLabel->setText(QStringLiteral("Профиль активен"));
		d->userHash->setText(view->data->loginHash);
		d->peerId->setText(d->usersService->currentUserPeerId());

		if (const auto card = d->usersService->identityCard()) {
			d->signKey->setText(QString::fromLatin1(card->signPublicKey.toBase64()));
			d->boxKey->setText(QString::fromLatin1(card->boxPublicKey.toBase64()));
			d->identityJson->setPlainText(d->usersService->publicIdentityJson());
		}
		else {
			d->signKey->clear();
			d->boxKey->clear();
			d->identityJson->clear();
		}
	}

	d->accounts->clear();
	if (d->usersService) {
		const auto names = d->usersService->registeredUsernames();
		d->accounts->addItems(names);
		if (authenticated) {
			const auto matches = d->accounts->findItems(
				d->usersService->currentUserName(), Qt::MatchExactly);
			if (!matches.isEmpty()) {
				d->accounts->setCurrentItem(matches.first());
			}
		}
		if (names.isEmpty()) {
			d->accounts->addItem(QStringLiteral("Нет сохранённых учётных записей"));
		}
	}

	d->copyPeerButton->setEnabled(authenticated && !d->peerId->text().isEmpty());
	d->copyCardButton->setEnabled(authenticated && !d->identityJson->toPlainText().isEmpty());
}
