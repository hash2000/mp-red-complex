#pragma once
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

/// Реестр фоновых задач приложения.
///
/// Задачи регистрируются по строковому id: редактор/модуль начинает задачу,
/// обновляет подпись и завершает её. UI статус-бара слушает tasksChanged()
/// и показывает индикатор. Реестр не зависит от конкретных модулей.
///
/// Глобального синглтона нет: экземпляр создаёт CommandController и отдаёт
/// его через контекст документа (`context->commandController()`), а документ
/// передаёт его своему виджету.
class BackgroundTaskRegistry : public QObject {
	Q_OBJECT
public:
	explicit BackgroundTaskRegistry(QObject* parent = nullptr);

	void beginTask(const QString& id, const QString& label);
	void updateTask(const QString& id, const QString& label);
	void endTask(const QString& id);

	int taskCount() const;
	QStringList labels() const;

signals:
	void tasksChanged();

private:
	QHash<QString, QString> tasks;
	QStringList order;
};
