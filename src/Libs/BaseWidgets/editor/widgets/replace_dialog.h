#pragma once
#include <QDialog>
#include <QString>

#include <functional>
#include <memory>

class PagedTextEditor;

/// Диалог поиска и замены в виртуальном редакторе.
///
/// Строка поиска копируется из строки поиска документа. Кнопка «Поиск»
/// запускает поиск, только если запрос отличается от текущего: общий поиск
/// документа и поиск диалога — одно состояние, повторный запуск не нужен.
/// Список показывает найденные фрагменты с текстом строки; двойной щелчок
/// переносит курсор к фрагменту, а кнопка рядом заменяет только его.
class ReplaceDialog final : public QDialog {
	Q_OBJECT
public:
	explicit ReplaceDialog(PagedTextEditor* editor, QWidget* parent = nullptr);
	~ReplaceDialog() override;

	/// Задать строку поиска и, если запрос уже выполнен, показать результат.
	void setQuery(const QString& query);
	QString query() const;

	/// Задать обработчик кнопки «Поиск». Документ синхронизирует с ним свою
	/// строку поиска. Без обработчика запрос уходит прямо в редактор.
	void setSearchHandler(std::function<void(const QString&)> handler);

	/// Обновить список совпадений (например, после правки в редакторе).
	void refreshResults();

private:
	class Private;
	std::unique_ptr<Private> d;
};
