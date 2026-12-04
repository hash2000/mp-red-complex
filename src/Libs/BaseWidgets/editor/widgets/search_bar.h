#pragma once
#include <QWidget>

class QHBoxLayout;
class QLabel;
class QLineEdit;

/// Общая строка поиска для всех документов.
///
/// Поле запроса, счётчик «текущее/всего», переходы по совпадениям, кнопка
/// настроек (ведёт в группу параметров документа) и закрытие. Документ может
/// добавить свои переключатели в `optionsLayout()` — они встают между счётчиком
/// и кнопками переходов, поэтому строка выглядит одинаково везде.
///
/// Внешний вид задаётся темой по objectName `DocumentSearchBar`.
class SearchBar : public QWidget {
	Q_OBJECT
public:
	explicit SearchBar(QWidget* parent = nullptr);

	QLineEdit* input() const;
	QLabel* counter() const;

	/// Контейнер для переключателей конкретного документа.
	QHBoxLayout* optionsLayout() const;

	/// Кнопки «предыдущее/следующее совпадение» (у проводника их нет).
	void setNavigationVisible(bool visible);

	void setPlaceholder(const QString& text);
	void focusSearch();
	/// currentIndex — с нуля; -1 означает «позиция не выбрана».
	void setCounter(int currentIndex, int total);
	/// Количество найденного без текущей позиции: «-/всего».
	void setCount(int total);
	void setBusy();
	void setMessage(const QString& text);

signals:
	void queryChanged(const QString& text);
	void nextRequested();
	void previousRequested();
	/// Нажата кнопка настроек: документ открывает свою группу параметров.
	void settingsRequested();
	void closeRequested();

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	QLineEdit* _input = nullptr;
	QLabel* _counter = nullptr;
	QHBoxLayout* _options = nullptr;
	QWidget* _navigation = nullptr;
};
