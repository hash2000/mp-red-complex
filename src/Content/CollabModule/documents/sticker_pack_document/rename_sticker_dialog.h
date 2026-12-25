#pragma once
#include <QDialog>

class QLineEdit;
class QLabel;

/// Диалог переименования одного стикера (имя в токене `:пак/имя:`).
class RenameStickerDialog final : public QDialog {
	Q_OBJECT

public:
	explicit RenameStickerDialog(QWidget* parent = nullptr);

	void setName(const QString& name);
	QString stickerName() const;

	void accept() override;

private:
	QLineEdit* nameEdit = nullptr;
	QLabel* errorLabel = nullptr;
};
