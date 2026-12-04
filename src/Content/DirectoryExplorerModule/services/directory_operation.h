#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class BackgroundTaskRegistry;
class DirectoryExplorerService;

/// Операция над элементами проводника: копирование, перемещение, удаление.
///
/// Операция регистрирует себя в BackgroundTaskRegistry, сообщает прогресс и
/// выполняет по одному элементу за оборот цикла событий: интерфейс остаётся
/// отзывчивым, а кнопки «пауза» и «отменить» успевают сработать. Пользователь
/// управляет задачей через реестр (`isPaused`, `isCancelRequested`), сама
/// операция лишь опрашивает его состояние.
///
/// Конфликт имён (`overwrite == false`) передаётся вызывающей стороне:
/// `ConflictHandler` показывает вопрос и возвращает true, чтобы повторить
/// элемент с перезаписью.
class DirectoryOperation : public QObject {
	Q_OBJECT
public:
	enum class Kind {
		Copy,
		Move,
		Remove,
	};
	Q_ENUM(Kind)

	/// Вернуть true — перезаписать существующий элемент и продолжить.
	using ConflictHandler = std::function<bool(const DirectoryAddress& source)>;

	DirectoryOperation(DirectoryExplorerService* service,
		BackgroundTaskRegistry* tasks, QObject* parent = nullptr);
	~DirectoryOperation() override;

	/// Запустить операцию над элементами. `target` нужен для копирования и
	/// перемещения. Возвращает id задачи реестра; пустая строка — не начали.
	QString start(Kind kind, const QList<DirectoryAddress>& sources,
		const DirectoryAddress& target, bool overwrite,
		const ConflictHandler& onConflict = {}, bool permanentDelete = false);

	bool isRunning() const;
	QString taskId() const;
	int total() const;
	int completed() const;

signals:
	void progressed(int done, int total);
	/// `cancelled` — операцию остановил пользователь; `ok` — без ошибок.
	void finished(bool ok, bool cancelled, int completed, const QString& error);

private:
	void scheduleNext();
	void runNext();
	void finish(bool ok, bool cancelled, const QString& error);
	bool applyOne(const DirectoryAddress& source, QString& error);
	static QString kindLabel(Kind kind);

	DirectoryExplorerService* _service = nullptr;
	QPointer<BackgroundTaskRegistry> _tasks;
	QString _taskId;
	Kind _kind = Kind::Copy;
	QList<DirectoryAddress> _sources;
	DirectoryAddress _target;
	bool _overwrite = false;
	/// Удалять насовсем, а не в корзину (для локальных адресов).
	bool _permanent = false;
	ConflictHandler _onConflict;
	int _next = 0;
	int _completed = 0;
	bool _running = false;
	bool _cancelled = false;
	QString _error;
};
