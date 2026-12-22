#pragma once
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

struct BoardTheme;
class QPainter;

/// Базовый элемент доски. Набор наследников расширяется: сейчас текстовая
/// карточка, карточка с форматированием и линия.
///
/// Элемент не является QObject. Владеет им Board; об изменениях элемент
/// сообщает через колбэки, которые назначает модель: так свойства можно менять
/// напрямую из панели свойств, а модель всё равно узнаёт об изменении и пишет
/// шаг undo.
class BoardItem {
public:
	enum class Kind {
		TextCard,
		HeaderCard,
		Line,
	};

	BoardItem(const BoardItem& other);
	BoardItem& operator=(const BoardItem&) = delete;
	virtual ~BoardItem() = default;

	Kind kind() const;
	QString id() const;

	/// Имя типа в JSON и обратное преобразование.
	static QString kindName(Kind kind);
	static std::optional<Kind> kindFromName(const QString& name);

	/// Идентификатор назначает модель при добавлении/вставке/восстановлении.
	void setId(const QString& id);

	bool selected() const;
	void setSelected(bool selected);

	bool locked() const;
	/// Собственная блокировка пользователем, без чужого сетевого захвата.
	/// От неё зависит глиф на элементе: владелец видит, что сам закрыл его.
	bool locallyLocked() const;
	/// Блокировка снимает выделение: заблокированный элемент нельзя выделить.
	/// Снятие лока выделение не возвращает (его восстанавливает модель) и
	/// освобождает элемент и от чужого сетевого захвата.
	void setLocked(bool locked);
	/// Временная блокировка чужим сетевым захватом; в JSON не пишется.
	bool remoteLocked() const;
	void setRemoteLocked(bool locked);

	/// Геометрический прямоугольник элемента в координатах доски без подписи.
	virtual QRectF rect() const = 0;
	/// Видимые границы, включая подпись снаружи карточки.
	virtual QRectF visualBounds() const;
	virtual void moveBy(const QPointF& delta) = 0;
	/// tolerance — допуск в координатах доски.
	virtual bool hitTest(const QPointF& point, qreal tolerance) const = 0;
	virtual std::unique_ptr<BoardItem> clone() const = 0;
	virtual void paint(QPainter& painter, const BoardTheme& theme) const = 0;

	/// Сериализация элемента. База пишет общие поля (id, kind, locked),
	/// наследник — свои.
	virtual QJsonObject toJson() const = 0;
	virtual bool fromJson(const QJsonObject& object, QString* error) = 0;

	/// Модель назначает колбэки всем добавленным элементам. Копия элемента
	/// (clone) колбэки не наследует — их назначает модель-владелец.
	void setChangeCallbacks(std::function<void()> aboutToChange,
		std::function<void()> changed);

protected:
	explicit BoardItem(Kind kind);

	/// Вызываются в начале и конце каждого изменения свойства: модель пишет
	/// undo и просит вид перерисоваться.
	void beginChange();
	void endChange();

	/// Общие поля JSON, которые пишут все элементы.
	QJsonObject baseJson() const;
	bool readBaseJson(const QJsonObject& object, QString* error);

private:
	Kind _kind;
	QString _id;
	bool _selected = false;
	bool _locked = false;
	bool _remoteLocked = false;
	std::function<void()> _aboutToChange;
	std::function<void()> _changed;
};
