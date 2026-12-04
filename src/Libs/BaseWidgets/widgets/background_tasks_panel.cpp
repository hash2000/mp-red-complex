#include "Libs/BaseWidgets/widgets/background_tasks_panel.h"
#include "Libs/Base/background_task_registry.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QProgressBar>
#include <QToolButton>
#include <QVBoxLayout>

BackgroundTasksPanel::BackgroundTasksPanel(BackgroundTaskRegistry* registry,
	QWidget* parent)
	: QWidget(parent, Qt::Popup)
	, _tasks(registry) {
	setObjectName(QStringLiteral("BackgroundTasksPanel"));
	setAttribute(Qt::WA_StyledBackground);
	setMinimumWidth(320);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);

	_empty = new QLabel(tr("Фоновых задач нет"), this);
	_empty->setObjectName(QStringLiteral("BackgroundTasksEmpty"));
	layout->addWidget(_empty);

	_rows = new QVBoxLayout(this);
	_rows->setContentsMargins(0, 0, 0, 0);
	_rows->setSpacing(6);
	layout->addLayout(_rows);

	if (_tasks) {
		connect(_tasks, &BackgroundTaskRegistry::tasksChanged, this,
			[this] { refresh(); });
		// Прогресс меняет только полоску: значение в прогресс-баре должно
		// обновляться без изменения состава задач.
		connect(_tasks, &BackgroundTaskRegistry::taskProgressChanged, this,
			[this] { refresh(); });
	}

	refresh();
}

void BackgroundTasksPanel::refresh() {
	if (!_tasks || !_rows) {
		return;
	}

	// Строки пересобираются целиком: задач одновременно немного, зато
	// состояние кнопок и прогресса всегда соответствует реестру.
	const QStringList ids = _tasks->taskIds();
	_empty->setVisible(ids.isEmpty());

	while (auto* item = _rows->takeAt(0)) {
		if (auto* widget = item->widget()) {
			widget->deleteLater();
		}
		delete item;
	}

	for (const auto& id : ids) {
		const auto info = _tasks->task(id);

		auto* row = new QWidget(this);
		row->setObjectName(QStringLiteral("BackgroundTaskRow"));
		auto* rowLayout = new QHBoxLayout(row);
		rowLayout->setContentsMargins(0, 0, 0, 0);
		rowLayout->setSpacing(6);

		auto* label = new QLabel(info.label, row);
		label->setObjectName(QStringLiteral("BackgroundTaskLabel"));
		label->setMinimumWidth(140);
		rowLayout->addWidget(label, 1);

		auto* bar = new QProgressBar(row);
		bar->setObjectName(QStringLiteral("BackgroundTaskProgress"));
		bar->setRange(0, info.progress < 0 ? 0 : 100);
		bar->setValue(info.progress < 0 ? 0 : info.progress);
		bar->setTextVisible(info.progress >= 0);
		bar->setFixedWidth(110);
		rowLayout->addWidget(bar);

		if (info.pausable) {
			auto* pause = new QToolButton(row);
			pause->setObjectName(QStringLiteral("BackgroundTaskPause"));
			pause->setText(info.paused ? QStringLiteral("▶") : QStringLiteral("⏸"));
			pause->setToolTip(info.paused ? tr("Продолжить") : tr("Пауза"));
			pause->setCursor(Qt::PointingHandCursor);
			pause->setFocusPolicy(Qt::NoFocus);
			const QString taskId = id;
			connect(pause, &QToolButton::clicked, this, [this, taskId, info] {
				_tasks->setTaskPaused(taskId, !info.paused);
			});
			rowLayout->addWidget(pause);
		}

		if (info.cancelable) {
			auto* cancel = new QToolButton(row);
			cancel->setObjectName(QStringLiteral("BackgroundTaskCancel"));
			cancel->setText(QStringLiteral("✕"));
			cancel->setToolTip(tr("Отменить"));
			cancel->setCursor(Qt::PointingHandCursor);
			cancel->setFocusPolicy(Qt::NoFocus);
			cancel->setEnabled(!info.cancelling);
			const QString taskId = id;
			connect(cancel, &QToolButton::clicked, this, [this, taskId] {
				_tasks->requestCancel(taskId);
			});
			rowLayout->addWidget(cancel);
		}

		_rows->addWidget(row);
	}
}

void BackgroundTasksPanel::updateRow(const QString& id) {
	Q_UNUSED(id);
	refresh();
}

void BackgroundTasksPanel::keyPressEvent(QKeyEvent* event) {
	if (event->key() == Qt::Key_Escape) {
		hide();
		return;
	}

	QWidget::keyPressEvent(event);
}
