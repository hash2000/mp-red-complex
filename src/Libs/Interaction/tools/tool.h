#pragma once
#include <QObject>

namespace Interaction {

/// Инструмент — это единица состояния «активен/неактивен» и владелец
/// прикладных данных (выделение, камера, кисть...). Tool ничего не знает о
/// мыши, GPU и конкретном виде: вся связь с видом идёт через ToolController.
///
/// Жизненный цикл:
///   - activate()   -> doActivate(), затем active = true и сигнал
///     toolActivated(this);
///   - deactivate() -> doDeactivate(), затем active = false и сигнал
///     toolDeactivated(this).
/// Если doActivate()/doDeactivate() вернули false, состояние не меняется и
/// сигнал не отправляется.
class Tool : public QObject {
	Q_OBJECT

public:
	explicit Tool(bool initiallyActive, QObject* parent = nullptr);
	~Tool() override;

	bool active() const {
		return _active;
	}

	/// true для «фоновых» инструментов (камера, навигация), которые активны
	/// с момента создания. Инструменты с initiallyActive == false считаются
	/// модальными: при активации они попадают в модальный стек ToolBox.
	bool initiallyActive() const {
		return _initiallyActive;
	}

	bool activate();
	bool deactivate();

	/// Сообщает видам, что инструменту нужно перерисоваться (например,
	/// изменились хэндлы). Не активирует и не деактивирует инструмент.
	void refreshViews();

	/// true, если инструмент считает выделение «своим». Используется
	/// ToolBox::selectionOwnedByTool().
	virtual bool ownsSelection() const;

signals:
	void toolActivated(Interaction::Tool* tool);
	void toolDeactivated(Interaction::Tool* tool);
	void refreshViewsRequested();
	/// Инструмент эмитит сигнал, когда меняется выделение его хэндлов.
	void toolHandleSelectionChanged();

private:
	virtual bool doActivate();
	virtual bool doDeactivate();

	bool _initiallyActive = false;
	bool _active = false;
};

} // namespace Interaction
