#include "Content/CollabModule/widgets/collab_lobby_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_network_service.h"
#include "Libs/DocumentsUI/themes/document_tab_theme.h"
#include "Libs/Engine/scripting/command_context.h"

#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

/// Поток карточек: слева направо, с переносом на новую строку.
class FlowLayout final : public QLayout {
public:
	explicit FlowLayout(QWidget* parent = nullptr, int spacing = 12)
		: QLayout(parent) {
		setSpacing(spacing);
	}
	~FlowLayout() override {
		while (auto* item = takeAt(0)) {
			delete item;
		}
	}

	void addItem(QLayoutItem* item) override {
		items.append(item);
	}
	int count() const override {
		return items.size();
	}
	QLayoutItem* itemAt(int index) const override {
		return index >= 0 && index < items.size() ? items.at(index) : nullptr;
	}
	QLayoutItem* takeAt(int index) override {
		return index >= 0 && index < items.size() ? items.takeAt(index) : nullptr;
	}
	Qt::Orientations expandingDirections() const override {
		return {};
	}
	bool hasHeightForWidth() const override {
		return true;
	}
	int heightForWidth(int width) const override {
		return doLayout(QRect(0, 0, width, 0), true);
	}
	void setGeometry(const QRect& rect) override {
		QLayout::setGeometry(rect);
		doLayout(rect, false);
	}
	QSize sizeHint() const override {
		return minimumSize();
	}
	QSize minimumSize() const override {
		QSize size;
		for (const auto* item : items) {
			size = size.expandedTo(item->minimumSize());
		}
		return size;
	}

private:
	int doLayout(const QRect& rect, bool testOnly) const {
		int x = rect.x();
		int y = rect.y();
		int lineHeight = 0;
		for (auto* item : items) {
			const QSize hint = item->sizeHint();
			if (x + hint.width() > rect.right() + 1 && lineHeight > 0) {
				x = rect.x();
				y += lineHeight + spacing();
				lineHeight = 0;
			}
			if (!testOnly) {
				item->setGeometry(QRect(QPoint(x, y), hint));
			}
			x += hint.width() + spacing();
			lineHeight = qMax(lineHeight, hint.height());
		}
		return y + lineHeight - rect.y();
	}

	QList<QLayoutItem*> items;
};

class CollabLobbyWidget::Private {
public:
	CollabHostService* host = nullptr;
	QWidget* gridContent = nullptr;
	FlowLayout* grid = nullptr;
	DocumentTabTheme theme;
};

CollabLobbyWidget::CollabLobbyWidget(CollabHostService* host, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	setObjectName(QStringLiteral("CollabLobbyRoot"));
	if (host && host->network()) {
		const auto context = host->network()->globalContext();
		if (context) {
			const QString themePath = context->variable(
				QStringLiteral("path.theme")).toString();
			if (!themePath.isEmpty()) {
				d->theme = DocumentTabTheme::loadFromThemeDirectory(themePath);
			}
		}
	}

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(16, 12, 16, 12);
	auto* header = new QHBoxLayout();
	auto* title = new QLabel(QStringLiteral("Лобби"), this);
	title->setObjectName(QStringLiteral("CollabLobbyTitle"));
	header->addWidget(title);
	header->addStretch(1);
	auto* refreshButton = new QPushButton(QStringLiteral("↻"), this);
	refreshButton->setToolTip(QStringLiteral("Обновить список комнат"));
	refreshButton->setObjectName(QStringLiteral("CollabLobbyRefresh"));
	header->addWidget(refreshButton);
	layout->addLayout(header);
	auto* hint = new QLabel(QStringLiteral(
		"Комнаты сервера. Войдите в комнату, чтобы открыть её документ."), this);
	hint->setObjectName(QStringLiteral("CollabLobbyHint"));
	layout->addWidget(hint);

	auto* scroll = new QScrollArea(this);
	scroll->setObjectName(QStringLiteral("CollabLobbyScroll"));
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	d->gridContent = new QWidget(scroll);
	d->gridContent->setObjectName(QStringLiteral("CollabLobbyGrid"));
	d->grid = new FlowLayout(d->gridContent);
	d->grid->setSpacing(12);
	d->grid->setContentsMargins(0, 8, 0, 8);
	scroll->setWidget(d->gridContent);
	layout->addWidget(scroll, 1);

	connect(refreshButton, &QPushButton::clicked, this,
		&CollabLobbyWidget::refresh);
	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			&CollabLobbyWidget::refresh);
		connect(host, &CollabHostService::remoteCatalogChanged, this,
			[this](const PeerId&) { refresh(); });
		connect(host, &CollabHostService::joinedServicesChanged, this,
			&CollabLobbyWidget::refresh);
	}
	refresh();
}

CollabLobbyWidget::~CollabLobbyWidget() = default;

void CollabLobbyWidget::refresh() {
	if (!d->host || !d->grid) {
		return;
	}
	while (d->grid->count() > 0) {
		auto* item = d->grid->takeAt(0);
		if (item->widget()) {
			item->widget()->deleteLater();
		}
		delete item;
	}

	for (const auto& room : d->host->lobby()) {
		if (!room.descriptor.visibleInLobby) {
			continue;
		}
		auto* card = new QFrame(d->gridContent);
		card->setObjectName(QStringLiteral("CollabLobbyCard"));
		card->setMinimumSize(270, 156);
		auto* cardLayout = new QVBoxLayout(card);
		cardLayout->setContentsMargins(14, 12, 14, 12);
		auto* top = new QHBoxLayout();
		const auto& document = room.descriptor.document;
		QString glyph = d->theme.glyphFor(document.documentClass,
			document.documentClass);
		if (glyph.isEmpty()) {
			glyph = QStringLiteral("📄");
		}
		auto* icon = new QLabel(glyph, card);
		icon->setObjectName(QStringLiteral("CollabLobbyGlyph"));
		const QColor color = d->theme.colorFor(document.documentClass,
			document.documentClass);
		if (color.isValid()) {
			QPalette palette = icon->palette();
			palette.setColor(QPalette::WindowText, color);
			icon->setPalette(palette);
		}
		top->addWidget(icon);
		auto* names = new QVBoxLayout();
		auto* name = new QLabel(room.descriptor.name, card);
		name->setObjectName(QStringLiteral("CollabLobbyRoomName"));
		auto* status = new QLabel(room.descriptor.enabled
			? QStringLiteral("● Доступна") : QStringLiteral("○ Недоступна"), card);
		status->setObjectName(QStringLiteral("CollabLobbyStatus"));
		status->setProperty("offline", !room.descriptor.enabled);
		names->addWidget(name);
		names->addWidget(status);
		top->addLayout(names, 1);
		cardLayout->addLayout(top);

		const int count = room.descriptor.lobbyParticipants.size();
		auto* participants = new QLabel(
			count == 0 ? QStringLiteral("Никого нет")
				: QStringLiteral("Участников: %1").arg(count), card);
		participants->setObjectName(QStringLiteral("CollabLobbyMeta"));
		cardLayout->addWidget(participants);
		cardLayout->addStretch(1);

		auto* actions = new QHBoxLayout();
		actions->addStretch(1);
		auto* who = new QPushButton(QStringLiteral("👥"), card);
		who->setObjectName(QStringLiteral("CollabLobbyIconButton"));
		who->setToolTip(QStringLiteral("Кто здесь"));
		who->setAccessibleName(QStringLiteral("Кто здесь"));
		auto* enterButton = new QPushButton(QStringLiteral("↪"), card);
		enterButton->setObjectName(QStringLiteral("CollabLobbyIconButton"));
		enterButton->setToolTip(QStringLiteral("Войти в комнату"));
		enterButton->setAccessibleName(QStringLiteral("Войти"));
		enterButton->setEnabled(room.descriptor.enabled);
		actions->addWidget(who);
		actions->addWidget(enterButton);
		cardLayout->addLayout(actions);
		const QStringList participantNames = room.descriptor.lobbyParticipants;
		connect(who, &QPushButton::clicked, this,
			[this, participantNames] { showParticipants(participantNames); });
		connect(enterButton, &QPushButton::clicked, this, [this, room] {
			enter(room.descriptor.id, room.descriptor.document.id,
				room.descriptor.document.documentClass, room.hostPeer);
		});
		d->grid->addWidget(card);
	}
}

void CollabLobbyWidget::showParticipants(const QStringList& names) {
	QDialog dialog(this);
	dialog.setWindowTitle(QStringLiteral("Кто в комнате"));
	auto* layout = new QVBoxLayout(&dialog);
	auto* list = new QListWidget(&dialog);
	list->addItems(names.isEmpty()
		? QStringList{ QStringLiteral("Пока никого нет") } : names);
	layout->addWidget(list);
	auto* close = new QPushButton(QStringLiteral("Закрыть"), &dialog);
	layout->addWidget(close);
	connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
	dialog.resize(320, 260);
	dialog.exec();
}

void CollabLobbyWidget::enter(const QString& serviceId,
	const QString& documentId, const QString& documentClass,
	const PeerId& hostPeer) {
	if (!d->host) {
		return;
	}
	QString error;
	if (!d->host->enterLobbyService(hostPeer, serviceId, &error)) {
		emit statusMessage(QStringLiteral("Не удалось войти: %1").arg(error), true);
		return;
	}
	emit enterServiceRequested(serviceId, documentId, documentClass, hostPeer);
}
