#pragma once
#include "Libs/Base/background_task_registry.h"

#include <QPointer>
#include <QStringList>
#include <QWidget>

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

private:
	/// Перечитать набор задач из реестра и обновить индикатор.
	void refresh();
	/// Перерисовать текст по текущему кэшу подписей (для анимации).
	void updateText();

	QPointer<BackgroundTaskRegistry> tasks;
	/// Кэш подписей: реестр запрашивается только при изменении задач, а
	/// анимация каждые 120 мс обходится без аллокаций.
	QStringList labels;
	QLabel* label = nullptr;
	QTimer* timer = nullptr;
	int frame = 0;
};
