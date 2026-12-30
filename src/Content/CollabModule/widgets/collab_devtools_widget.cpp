#include "Content/CollabModule/widgets/collab_devtools_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_room_host_service.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"

#include <QComboBox>
#include <QDateTime>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QTabBar>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

class CollabDevToolsWidget::Private {
public:
	CollabDevToolsWidget* q = nullptr;
	CollabHostService* host = nullptr;
	CollabNetworkService* network = nullptr;
	LanguageService* languages = nullptr;
	FormatterPluginManager* formatters = nullptr;
	QTableWidget* table = nullptr;
	QTabWidget* tabs = nullptr;
	QPushButton* pauseButton = nullptr;
	QPushButton* clearButton = nullptr;
	QVector<CollabDebugEvent> events;
	bool paused = false;
};

CollabDevToolsWidget::CollabDevToolsWidget(CollabHostService* host,
	CollabNetworkService* network, LanguageService* languages,
	FormatterPluginManager* formatters, QWidget* parent,
	CollabRoomHostService* roomHost)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->host = host;
	d->network = network;
	d->languages = languages;
	d->formatters = formatters;
	setObjectName(QStringLiteral("CollabDevToolsRoot"));

	d->tabs = new QTabWidget(this);
	auto* eventsPage = new QWidget(d->tabs);
	auto* eventsLayout = new QVBoxLayout(eventsPage);
	eventsLayout->setContentsMargins(0, 0, 0, 0);
	d->table = new QTableWidget(eventsPage);
	d->table->setObjectName(QStringLiteral("CollabDevToolsEvents"));
	d->table->setColumnCount(4);
	d->table->setHorizontalHeaderLabels({
		QStringLiteral("Сервис"), QStringLiteral("Пользователь"),
		QStringLiteral("Направление"), QStringLiteral("Payload") });
	d->table->horizontalHeader()->setSectionResizeMode(0,
		QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(1,
		QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(2,
		QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
	d->table->verticalHeader()->setVisible(false);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->setSelectionMode(QAbstractItemView::SingleSelection);
	auto* eventTools = new QHBoxLayout();
	d->pauseButton = new QPushButton(QStringLiteral("⏸"), eventsPage);
	d->pauseButton->setObjectName(QStringLiteral("CollabDevToolsPause"));
	d->pauseButton->setToolTip(QStringLiteral("Приостановить добавление событий"));
	d->pauseButton->setAccessibleName(QStringLiteral("Пауза"));
	d->pauseButton->setFixedWidth(32);
	d->clearButton = new QPushButton(QStringLiteral("🗑"), eventsPage);
	d->clearButton->setObjectName(QStringLiteral("CollabDevToolsClear"));
	d->clearButton->setToolTip(QStringLiteral("Очистить список событий"));
	d->clearButton->setAccessibleName(QStringLiteral("Очистить"));
	d->clearButton->setFixedWidth(32);
	eventTools->addWidget(d->pauseButton);
	eventTools->addWidget(d->clearButton);
	eventTools->addStretch(1);
	eventsLayout->addLayout(eventTools);
	eventsLayout->addWidget(d->table);
	d->tabs->addTab(eventsPage, QStringLiteral("События"));
	d->tabs->setTabsClosable(true);
	// Вкладка со списком событий всегда остаётся открытой; закрывать можно
	// только вкладки с подробностями.
	d->tabs->tabBar()->setTabButton(0, QTabBar::RightSide, nullptr);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->tabs);

	connect(d->table, &QTableWidget::cellDoubleClicked, this,
		[this](int row, int) { openEventTab(row); });
	connect(d->pauseButton, &QPushButton::clicked, this, [this] {
		d->paused = !d->paused;
		d->pauseButton->setText(d->paused
			? QStringLiteral("▶") : QStringLiteral("⏸"));
		d->pauseButton->setToolTip(d->paused
			? QStringLiteral("Продолжить добавление событий")
			: QStringLiteral("Приостановить добавление событий"));
	});
	connect(d->clearButton, &QPushButton::clicked, this, [this] {
		d->events.clear();
		d->table->setRowCount(0);
	});
	connect(d->tabs, &QTabWidget::tabCloseRequested, this,
		[this](int index) {
			if (index <= 0) {
				return;
			}
			QWidget* page = d->tabs->widget(index);
			d->tabs->removeTab(index);
			if (page) {
				page->deleteLater();
			}
		});
	if (host) {
		connect(host, &CollabHostService::debugEvent, this,
			[this](const CollabDebugEvent& event) { addEvent(event); });
	}
	if (roomHost) {
		connect(roomHost, &CollabRoomHostService::debugEvent, this,
			[this](const CollabDebugEvent& event) { addEvent(event); });
	}
}

CollabDevToolsWidget::~CollabDevToolsWidget() = default;

void CollabDevToolsWidget::refresh() {
	const auto events = d->events;
	d->events.clear();
	d->table->setRowCount(0);
	for (const auto& event : events) {
		addEvent(event);
	}
}

void CollabDevToolsWidget::addEvent(const CollabDebugEvent& event) {
	if (d->paused) {
		return;
	}
	d->events.append(event);
	while (d->events.size() > 2000) {
		d->events.removeFirst();
	}
	const int row = d->table->rowCount();
	d->table->insertRow(row);
	auto* service = new QTableWidgetItem(event.serviceName.isEmpty()
		? event.serviceId : event.serviceName);
	auto* user = new QTableWidgetItem(event.user);
	auto* direction = new QTableWidgetItem(
		event.direction == QStringLiteral("out") ? QStringLiteral("→")
			: QStringLiteral("←"));
	QString payload = QString::fromUtf8(event.payload);
	payload.replace(QLatin1Char('\n'), QLatin1Char(' '));
	if (payload.size() > 160) {
		payload = payload.left(157) + QStringLiteral("...");
	}
	auto* body = new QTableWidgetItem(payload);
	d->table->setItem(row, 0, service);
	d->table->setItem(row, 1, user);
	d->table->setItem(row, 2, direction);
	d->table->setItem(row, 3, body);
}

void CollabDevToolsWidget::openEventTab(int row) {
	if (row < 0 || row >= d->events.size()) {
		return;
	}
	const CollabDebugEvent event = d->events.at(row);
	auto* page = new QWidget(d->tabs);
	auto* layout = new QVBoxLayout(page);
	const auto addField = [layout, page](const QString& name,
		const QString& value) {
		auto* label = new QLabel(QStringLiteral("<b>%1</b>: %2")
			.arg(name.toHtmlEscaped(), value.toHtmlEscaped()), page);
		label->setTextInteractionFlags(Qt::TextSelectableByMouse);
		layout->addWidget(label);
	};
	addField(QStringLiteral("Сервис"), event.serviceName.isEmpty()
		? event.serviceId : event.serviceName);
	addField(QStringLiteral("Пользователь"), event.user);
	addField(QStringLiteral("Направление"),
		event.direction == QStringLiteral("out") ? QStringLiteral("исходящее")
			: QStringLiteral("входящее"));
	addField(QStringLiteral("Время"), QDateTime::fromMSecsSinceEpoch(
		event.timestampMs).toString(Qt::ISODateWithMs));

	auto* tools = new QHBoxLayout();
	auto* languageCombo = new QComboBox(page);
	languageCombo->setObjectName(QStringLiteral("CollabDevToolsLanguage"));
	languageCombo->addItem(QStringLiteral("Без подсветки"), QString());
	if (d->languages) {
		for (const auto* language : d->languages->languages()) {
			if (!language) {
				continue;
			}
			languageCombo->addItem(language->info.name.isEmpty()
				? language->id() : language->info.name, language->id());
		}
	}
	tools->addWidget(new QLabel(QStringLiteral("Язык:"), page));
	tools->addWidget(languageCombo, 1);
	auto* openButton = new QToolButton(page);
	openButton->setText(QStringLiteral("↗"));
	openButton->setToolTip(QStringLiteral("Открыть в редакторе"));
	openButton->setAccessibleName(QStringLiteral("Открыть в редакторе"));
	tools->addWidget(openButton);
	layout->addLayout(tools);

	auto* editor = new PagedTextEditor(page);
	editor->setReadOnly(true);
	if (d->languages) {
		editor->setLanguageService(d->languages);
	}
	if (d->formatters) {
		editor->setFormatterManager(d->formatters);
	}
	editor->newDocument();
	editor->setText(QString::fromUtf8(event.payload));
	layout->addWidget(editor, 1);

	const auto applyLanguage = [this, editor, languageCombo] {
		const QString id = languageCombo->currentData().toString();
		if (!d->languages || id.isEmpty()) {
			return;
		}
		const auto* language = d->languages->language(id);
		if (!language) {
			return;
		}
		editor->setContentType(language->info.mimeType);
		editor->formatDocument();
	};
	connect(languageCombo, &QComboBox::currentIndexChanged, page,
		[applyLanguage](int) { applyLanguage(); });
	connect(openButton, &QToolButton::clicked, this,
		[this, editor] {
			emit openInEditorRequested(editor->text());
		});
	for (int i = 0; i < languageCombo->count(); i++) {
		if (languageCombo->itemData(i).toString() == QStringLiteral("json")) {
			languageCombo->setCurrentIndex(i);
			applyLanguage();
			break;
		}
	}

	d->tabs->addTab(page, QStringLiteral("Событие %1").arg(
		d->tabs->count()));
	d->tabs->setCurrentWidget(page);
}
