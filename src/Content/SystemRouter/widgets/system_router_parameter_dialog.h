#pragma once
#include <QDialog>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

class LanguageService;
class PagedTextEditor;

/// Диалог добавления и изменения параметра узла SystemRouter.
///
/// Поля: имя, набор mime-типов (выбирается тем же диалогом, что и в остальных
/// местах системы) и значение. Значение редактируется в text-editor
/// (`PagedTextEditor`): длинный текст, JSON и скрипты правятся в нём, а не в
/// однострочном поле. Один диалог используется и для кнопки «+» в списке
/// параметров, и для кнопки изменения параметра.
class SystemRouterParameterDialog final : public QDialog {
	Q_OBJECT
public:
	enum class Mode {
		Add,
		Edit,
	};

	explicit SystemRouterParameterDialog(Mode mode, QWidget* parent = nullptr);
	~SystemRouterParameterDialog() override;

	QString name() const;
	void setName(const QString& name);

	QStringList mimeTypes() const;
	void setMimeTypes(const QStringList& mimeTypes);

	/// Текст значения в text-editor.
	QString value() const;
	void setValue(const QString& text);

	/// mime-типы, которые предлагаются помимо стандартных: служебные пометки
	/// маршрутизатора и языки из базы подсветки.
	void setSuggestedMimeTypes(const QStringList& mimeTypes);

	/// Проверка имени при подтверждении; false — диалог остаётся открытым и
	/// показывает ошибку. Пустое имя отклоняется всегда.
	void setNameValidator(std::function<bool(const QString&)> validator);

	/// Сервис подсветки для text-editor значения.
	void setLanguageService(const LanguageService* service);
	const LanguageService* languageService() const;

	/// Ширина табуляции в text-editor значения (в символах). Документ
	/// передаёт системный параметр `documents.text.tab.spaces`, чтобы
	/// редактор значения совпадал с просмотром узла.
	void setTabSpaces(int spaces);
	int tabSpaces() const;

	/// Подтвердить диалог: проверяет имя (пустое/дубликат отклоняются и
	/// показывают ошибку), затем закрывает его.
	void accept() override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
