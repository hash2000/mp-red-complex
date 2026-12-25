#pragma once
#include <QDialog>

class QLineEdit;
class QLabel;

/// Диалог параметров нового (или переименованного) стикер-пака: код, название,
/// описание. Проверяет формат кода до принятия диалога и не закрывается при
/// некорректном коде, показывая подсказку в самом диалоге.
class NewStickerPackDialog final : public QDialog {
	Q_OBJECT

public:
	explicit NewStickerPackDialog(QWidget* parent = nullptr,
		bool editingExisting = false);

	void setParams(const QString& code, const QString& title,
		const QString& description);
	QString packCode() const;
	QString packTitle() const;
	QString packDescription() const;

	void accept() override;

private:
	QLineEdit* codeEdit = nullptr;
	QLineEdit* titleEdit = nullptr;
	QLineEdit* descriptionEdit = nullptr;
	QLabel* errorLabel = nullptr;
};
