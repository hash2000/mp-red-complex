#include "Libs/BaseWidgets/widgets/background_tasks_indicator.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>

BackgroundTasksIndicator::BackgroundTasksIndicator(BackgroundTaskRegistry* registry,
	QWidget* parent)
	: QWidget(parent)
	, tasks(registry)
	, label(new QLabel(this))
	, timer(new QTimer(this)) {
	setObjectName(QStringLiteral("BackgroundTasksIndicator"));
	label->setObjectName(QStringLiteral("BackgroundTasksIndicatorLabel"));
	label->setContentsMargins(4, 0, 4, 0);

	auto* layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(label);

	timer->setInterval(120);
	connect(timer, &QTimer::timeout, this, [this] {
		frame = (frame + 1) % 8;
		updateText();
	});
	if (tasks) {
		connect(tasks, &BackgroundTaskRegistry::tasksChanged, this,
			[this] {
				refresh();
			});
	}

	hide();
	refresh();
}

void BackgroundTasksIndicator::refresh() {
	labels = tasks ? tasks->labels() : QStringList();
	if (labels.isEmpty()) {
		timer->stop();
		hide();
		return;
	}

	if (!timer->isActive()) {
		timer->start();
	}
	show();
	updateText();
}

void BackgroundTasksIndicator::updateText() {
	static const QStringList frames = {
		QStringLiteral("⠋"), QStringLiteral("⠙"), QStringLiteral("⠹"),
		QStringLiteral("⠸"), QStringLiteral("⠼"), QStringLiteral("⠴"),
		QStringLiteral("⠦"), QStringLiteral("⠧")
	};
	if (labels.isEmpty()) {
		hide();
		return;
	}

	const QString spinner = frames.at(frame % frames.size());
	if (labels.size() == 1) {
		label->setText(QStringLiteral("%1  %2").arg(spinner, labels.first()));
	}
	else {
		label->setText(QStringLiteral("%1  %2 задач").arg(spinner)
			.arg(labels.size()));
	}
	label->setToolTip(labels.join(QLatin1Char('\n')));
}
