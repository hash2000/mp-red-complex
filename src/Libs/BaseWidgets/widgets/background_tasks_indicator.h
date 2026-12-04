#pragma once
#include "Libs/Base/background_task_registry.h"

#include <QPointer>
#include <QStringList>
#include <QWidget>

class BackgroundTasksPanel;
class QLabel;
class QTimer;

/// Индикатор фоновых задач для статус-бара приложения.
///
/// Показывает вращающийся значок и подпись/количество активных задач.
/// Реестр приходит от владельца окна: его создаёт CommandController и отдаёт
/// через контекст, поэтому глобального синглтона нет.
class BackgroundTasksIndicator : public QWidget {
	Q_OBJECT
public:
	explicit BackgroundTasksIndicator(BackgroundTaskRegistry* registry,
		QWidget* parent = nullptr);

	/// Нажатие открывает панель задач (прогресс, пауза, отмена).
	void mousePressEvent(QMouseEvent* event) override;

private:
	/// Перечитать набор задач из реестра и обновить индикатор.
	void refresh();
	/// Перерисовать текст по текущему кэшу подписей (для анимации).
	void updateText();
	/// Показать/скрыть панель задач с прогресс-барами.
	void togglePanel();

	QPointer<BackgroundTaskRegistry> tasks;
	/// Кэш подписей: реестр запрашивается только при изменении задач, а
	/// анимация каждые 120 мс обходится без аллокаций.
	QStringList labels;
	QLabel* label = nullptr;
	QTimer* timer = nullptr;
	BackgroundTasksPanel* panel = nullptr;
	int frame = 0;
};
