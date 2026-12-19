#pragma once
#include <QDialog>

#include <memory>

/// Диалог параметров копирования выделения таблицы результата.
///
/// Пользователь выбирает разделитель столбцов и строк; оба комбо
/// редактируемые, поэтому кроме готовых `\t`, `;`, `:`, `,` и `\n`, `|`
/// можно ввести свою последовательность. В значениях понимаются escape-
/// последовательности `\t`, `\n` и `\r`.
class DatabaseQueryCopyDialog final : public QDialog {
	Q_OBJECT
public:
	explicit DatabaseQueryCopyDialog(QWidget* parent = nullptr);
	~DatabaseQueryCopyDialog() override;

	/// Разделитель между значениями столбцов (после раскодирования).
	QString columnDelimiter() const;
	/// Разделитель между строками (после раскодирования).
	QString rowDelimiter() const;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
