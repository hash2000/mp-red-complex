#pragma once
#include <QWidget>

#include <memory>

class DiagnosticsService;

/// Панель диагностики: кнопки действий и последние записи журнала.
///
/// Подробные сведения вынесены в диалог `DiagnosticsInfoDialog` (кнопка
/// «Инфо»): панель остаётся компактной, а всё, что нужно для отчёта,
/// открывается по требованию.
class DiagnosticsWidget final : public QWidget {
	Q_OBJECT

public:
	explicit DiagnosticsWidget(DiagnosticsService* service, QWidget* parent = nullptr);
	~DiagnosticsWidget() override;

	DiagnosticsService* service() const;

public slots:
	/// Перечитать состояние из службы диагностики.
	void refresh();
	/// Открыть диалог сведений (повторный вызов активирует открытый).
	void openInfo();
	void buildBundle();
	void uploadReports();

signals:
	void statusChanged(const QString& message, bool error);

private:
	class Private;
	std::unique_ptr<Private> d;
};
