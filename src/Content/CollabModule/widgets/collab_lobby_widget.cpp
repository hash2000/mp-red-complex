#include "Content/CollabModule/widgets/collab_lobby_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_network_service.h"
#include "Libs/DocumentsUI/themes/document_tab_theme.h"
#include "Libs/Engine/scripting/command_context.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

class CollabLobbyWidget::Private {
public:
	CollabHostService* host = nullptr;
	QTreeWidget* tree = nullptr;
	QLabel* serverLabel = nullptr;
	DocumentTabTheme theme;
	QString serverName;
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

	d->serverLabel = new QLabel(this);
	d->serverLabel->setObjectName(QStringLiteral("CollabLobbyServer"));
	layout->addWidget(d->serverLabel);

	auto* hint = new QLabel(QStringLiteral(
		"Сервисы сервера. Двойной щелчок входит в комнату, "
		"одинарный — сворачивает или разворачивает участников."), this);
	hint->setObjectName(QStringLiteral("CollabLobbyHint"));
	hint->setWordWrap(true);
	layout->addWidget(hint);

	d->tree = new QTreeWidget(this);
	d->tree->setObjectName(QStringLiteral("CollabLobbyTree"));
	d->tree->setHeaderHidden(true);
	d->tree->setColumnCount(2);
	d->tree->setRootIsDecorated(true);
	d->tree->setItemsExpandable(true);
	d->tree->setUniformRowHeights(true);
	d->tree->setFrameShape(QFrame::NoFrame);
	d->tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	d->tree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
	d->tree->setColumnWidth(1, 32);
	layout->addWidget(d->tree, 1);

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
	if (!d->host || !d->tree) {
		return;
	}
	QSet<QString> expanded;
	for (int i = 0; i < d->tree->topLevelItemCount(); i++) {
		auto* item = d->tree->topLevelItem(i);
		if (item && item->isExpanded()) {
			expanded.insert(item->data(0, Qt::UserRole).toString());
		}
	}
	d->tree->clear();
	QString serverName = d->host->serverName();
	for (const auto& room : d->host->lobby()) {
		if (!room.descriptor.serverName.isEmpty()) {
			serverName = room.descriptor.serverName;
			break;
		}
	}
	if (d->serverName != serverName) {
		d->serverName = serverName;
		emit serverNameChanged(serverName);
	}
	if (d->serverLabel) {
		d->serverLabel->setText(QStringLiteral("Сервер: %1")
			.arg(serverName));
	}

	for (const auto& room : d->host->lobby()) {
		if (!room.descriptor.visibleInLobby) {
			continue;
		}
		const auto& document = room.descriptor.document;
		QString glyph = d->theme.glyphFor(document.documentClass,
			document.documentClass);
		if (glyph.isEmpty()) {
			glyph = QStringLiteral("📄");
		}
		auto* serviceItem = new QTreeWidgetItem(d->tree);
		serviceItem->setText(0, QStringLiteral("%1  %2")
			.arg(glyph, room.descriptor.name));
		serviceItem->setData(0, Qt::UserRole, room.descriptor.id);
		serviceItem->setData(0, Qt::UserRole + 1, document.id);
		serviceItem->setData(0, Qt::UserRole + 2, document.documentClass);
		serviceItem->setData(0, Qt::UserRole + 3, room.hostPeer);
		const QColor color = d->theme.colorFor(document.documentClass,
			document.documentClass);
		if (color.isValid()) {
			serviceItem->setForeground(0, color);
		}
		serviceItem->setToolTip(0, room.descriptor.id);
		if (!room.descriptor.enabled) {
			serviceItem->setFlags(serviceItem->flags() & ~Qt::ItemIsEnabled);
			serviceItem->setForeground(0, palette().color(
				QPalette::Disabled, QPalette::WindowText));
			serviceItem->setText(0, QStringLiteral("%1  %2 (недоступен)")
				.arg(glyph, room.descriptor.name));
		}
		auto* enterButton = new QToolButton(d->tree);
		enterButton->setObjectName(QStringLiteral("CollabLobbyEnter"));
		enterButton->setText(QStringLiteral("→"));
		enterButton->setAutoRaise(true);
		enterButton->setFixedWidth(28);
		enterButton->setToolTip(QStringLiteral("Войти в комнату"));
		enterButton->setAccessibleName(QStringLiteral("Войти"));
		enterButton->setEnabled(room.descriptor.enabled);
		const QString serviceId = room.descriptor.id;
		const QString documentId = document.id;
		const QString documentClass = document.documentClass;
		const PeerId hostPeer = room.hostPeer;
		connect(enterButton, &QToolButton::clicked, this,
			[this, serviceId, documentId, documentClass, hostPeer] {
				enter(serviceId, documentId, documentClass, hostPeer);
			});
		d->tree->setItemWidget(serviceItem, 1, enterButton);
		const QStringList participants = room.descriptor.lobbyParticipants;
		if (participants.isEmpty()) {
			auto* empty = new QTreeWidgetItem(serviceItem);
			empty->setText(0, QStringLiteral("Участников нет"));
			empty->setForeground(0, palette().color(
				QPalette::Disabled, QPalette::WindowText));
		}
		else {
			for (const auto& name : participants) {
				auto* participant = new QTreeWidgetItem(serviceItem);
				participant->setText(0, QStringLiteral("👤  %1").arg(name));
			}
		}
		serviceItem->setExpanded(expanded.contains(room.descriptor.id));
	}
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
