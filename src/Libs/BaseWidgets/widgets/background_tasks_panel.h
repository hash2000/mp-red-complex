#pragma once
#include <QPointer>
#include <QWidget>

class BackgroundTaskRegistry;
class QLabel;
class QVBoxLayout;

/// Панель фоновых задач: подпись, прогресс-бар и кнопки управления.
///
/// Открывается по нажатию на индикатор в статус-баре. Для каждой задачи —
/// строка с названием, прогрессом и кнопками «пауза/продолжить» и «отменить»
/// (кнопки видны, только если задача это поддерживает). Панель — всплывающая:
/// закрывается по Esc или щелчку вне её.
class BackgroundTasksPanel : public QWidget {
	Q_OBJECT
public:
	explicit BackgroundTasksPanel(BackgroundTaskRegistry* registry,
		QWidget* parent = nullptr);

	/// Перестроить строки по состоянию реестра.
	void refresh();

protected:
	void keyPressEvent(QKeyEvent* event) override;

private:
	void updateRow(const QString& id);

	QPointer<BackgroundTaskRegistry> _tasks;
	QVBoxLayout* _rows = nullptr;
	QLabel* _empty = nullptr;
};
