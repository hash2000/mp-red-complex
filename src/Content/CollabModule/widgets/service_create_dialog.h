#pragma once
#include <QDialog>
#include <QString>

#include <memory>

class QComboBox;
class QLineEdit;
class CommandContext;

/// Простое создание сервиса из документа: имя, документ и хранилище.
class ServiceCreateDialog final : public QDialog {
	Q_OBJECT

public:
	explicit ServiceCreateDialog(std::shared_ptr<CommandContext> context,
		QWidget* parent = nullptr);
	~ServiceCreateDialog() override;

	QString serviceName() const;
	QString documentClass() const;
	QString documentId() const;
	QString title() const;
	QString storageKind() const;
	QString storageRef() const;

	void accept() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
