#pragma once
#include "Content/FetchApiModule/models/fetch_api_header.h"

#include <QDialog>

#include <memory>

class FetchApiHeadersService;

/// Диалог выбора известных HTTP-заголовков.
///
/// Список берётся из базы `fetch_api` (сервис `FetchApiHeadersService`); без
/// базы показывается стандартный набор. Пользователь отмечает нужные
/// заголовки, а свой заголовок может сохранить в базу — он появится в списке
/// для следующих запросов.
class FetchHeaderDialog final : public QDialog {
	Q_OBJECT
public:
	explicit FetchHeaderDialog(FetchApiHeadersService* service,
		QWidget* parent = nullptr);
	~FetchHeaderDialog() override;

	/// Отмеченные пользователем заголовки (для добавления в редактор).
	QList<FetchApiHeader> selectedHeaders() const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
