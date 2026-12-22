#pragma once
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

/// Реестр фоновых задач приложения.
///
/// Задачи регистрируются по строковому id: редактор/модуль начинает задачу,
/// обновляет подпись и прогресс, завершает её. UI статус-бара слушает
/// tasksChanged() и показывает индикатор, а панель задач — прогресс-бары и
/// кнопки «пауза/продолжить» и «отменить».
///
/// Задача может попросить остановиться (`requestCancel`) или встать на паузу
/// (`setTaskPaused`); рабочая сторона опрашивает `isCancelRequested()` и
/// `isPaused()`. Реестр сам ничего не останавливает — он только передаёт
/// намерение пользователя.
///
/// Подпись задачи всегда однострочная: переводы строк и прочие пробельные
/// последовательности схлопываются в один пробел (`QString::simplified()`).
/// Подпись показывается в статус-баре, и многострочный текст (например,
/// вставленный в поле поиска) вытянул бы его по вертикали.
///
/// Глобального синглтона нет: экземпляр создаёт CommandController и отдаёт
/// его через контекст документа (`context->commandController()`), а документ
/// передаёт его своему виджету.
class BackgroundTaskRegistry : public QObject {
	Q_OBJECT
public:
	/// Состояние задачи.
	struct TaskInfo {
		QString label;
		/// Прогресс в процентах; -1 — неизвестен (неопределённый).
		int progress = -1;
		/// Можно приостановить и продолжить.
		bool pausable = false;
		/// Можно отменить.
		bool cancelable = false;
		bool paused = false;
		/// Пользователь запросил отмену (рабочая сторона ещё не завершилась).
		bool cancelling = false;
	};

	explicit BackgroundTaskRegistry(QObject* parent = nullptr);

	/// Зарегистрировать задачу. Повторный вызов с тем же id обновляет подпись.
	void beginTask(const QString& id, const QString& label,
		bool pausable = false, bool cancelable = false);
	void updateTask(const QString& id, const QString& label);
	/// Прогресс 0..100; -1 — неизвестен.
	void setTaskProgress(const QString& id, int progress);
	void endTask(const QString& id);

	/// Запрос из UI: приостановить или продолжить задачу.
	void setTaskPaused(const QString& id, bool paused);
	/// Запрос из UI: отменить задачу.
	void requestCancel(const QString& id);

	bool isPaused(const QString& id) const;
	bool isCancelRequested(const QString& id) const;
	bool hasTask(const QString& id) const;

	int taskCount() const;
	QStringList labels() const;
	/// id задач в порядке появления.
	QStringList taskIds() const;
	TaskInfo task(const QString& id) const;

signals:
	void tasksChanged();
	void taskProgressChanged(const QString& id, int progress);
	void taskPausedChanged(const QString& id, bool paused);
	void taskCancelRequested(const QString& id);

private:
	void emitTaskChanged();

	QHash<QString, TaskInfo> tasks;
	QStringList order;
};
