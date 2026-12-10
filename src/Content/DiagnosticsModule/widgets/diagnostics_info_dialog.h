#pragma once
#include <QDialog>

#include <memory>

class DiagnosticsService;

/// Диалог сведений о диагностике.
///
/// Все значения — только для чтения, но выделяются и копируются (Ctrl+C,
/// контекстное меню): по ним пользователь и поддержка собирают отчёт.
/// Рядом с каталогами журнала и отчётов — кнопки их открытия.
class DiagnosticsInfoDialog final : public QDialog {
	Q_OBJECT

public:
	explicit DiagnosticsInfoDialog(DiagnosticsService* service, QWidget* parent = nullptr);
	~DiagnosticsInfoDialog() override;

	/// Перечитать состояние службы в поля диалога.
	void refresh();

protected:
	void showEvent(QShowEvent* event) override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
