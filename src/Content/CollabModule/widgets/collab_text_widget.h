#pragma once
#include <QPlainTextEdit>

#include <memory>

class CollabService;

/// Простое текстовое поле, синхронизирующее правки с TextReplica.
///
/// Виджет вычисляет один непрерывный diff между старым и новым текстом и
/// превращает его в CRDT-операции. Программное обновление из модели защищено
/// флагом, поэтому петли «правка → модель → правка» нет.
class CollabTextWidget final : public QPlainTextEdit {
	Q_OBJECT

public:
	explicit CollabTextWidget(CollabService* service, QWidget* parent = nullptr);
	~CollabTextWidget() override;

	CollabService* service() const;

public slots:
	void refreshFromModel();

private slots:
	void onTextEdited();
	void onCursorMoved();

private:
	void applyDiff(const QString& oldText, const QString& newText);

	struct Private;
	std::unique_ptr<Private> d;
};
