#pragma once
#include <QWidget>

#include <memory>

class LanguageService;

/// Редактор правил подсветки.
///
/// Позволяет описать язык теми же простыми правилами, что и базовые
/// (`pattern` или `start`/`end` со ссылкой на стиль темы), и сохранить его в
/// базу данных `highlighting`. Любой язык из базы можно изменить или удалить.
class HighlightingRulesWidget : public QWidget {
	Q_OBJECT
public:
	explicit HighlightingRulesWidget(LanguageService* languages, QWidget* parent = nullptr);
	~HighlightingRulesWidget() override;

	/// Перечитать список языков и текущий вариант.
	void reload();

	/// Сохранить текущий вариант в базу.
	bool save(QString* error = nullptr);

	bool isModified() const;
	QString currentLanguageId() const;

signals:
	/// Текущий вариант сохранён и применён.
	void languageSaved(const QString& id);
	/// Состояние изменилось (есть несохранённые правки).
	void modifiedChanged(bool modified);
	/// Сообщение для консоли приложения.
	void statusMessage(const QString& message, bool error);

private:
	class Private;
	std::unique_ptr<Private> d;
};
