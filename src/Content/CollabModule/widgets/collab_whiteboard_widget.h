#pragma once
#include <QPointF>
#include <QVector>
#include <QWidget>

class CollabService;

/// Доска: свободные штрихи, синхронизируемые через WhiteboardReplica.
class CollabWhiteboardWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabWhiteboardWidget(CollabService* service, QWidget* parent = nullptr);

	CollabService* service() const;

public slots:
	void refresh();

protected:
	void paintEvent(QPaintEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;

private:
	CollabService* collabService = nullptr;
	QVector<QPointF> stroke;
	QString strokeColor = QStringLiteral("#61afef");
	double strokeWidth = 2.0;
};
