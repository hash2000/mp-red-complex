#pragma once
#include <QDialog>
#include <QString>

#include <memory>

class QComboBox;
class QLineEdit;

/// Простое создание сервиса из документа: имя, документ и хранилище.
class ServiceCreateDialog final : public QDialog {
	Q_OBJECT

public:
	explicit ServiceCreateDialog(QWidget* parent = nullptr);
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
