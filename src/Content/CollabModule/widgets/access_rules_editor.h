#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Редактор матрицы прав сервиса: правила субъект/область/ключ/значение.
class AccessRulesEditor final : public QWidget {
	Q_OBJECT

public:
	explicit AccessRulesEditor(CollabHostService* host, const QString& serviceId,
		QWidget* parent = nullptr);
	~AccessRulesEditor() override;

	QString serviceId() const;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);

private:
	void addRule();
	void removeSelected();
	void updateValueHint();

	class Private;
	std::unique_ptr<Private> d;
};
