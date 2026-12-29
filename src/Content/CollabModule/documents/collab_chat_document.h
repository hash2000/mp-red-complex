#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>
#include <memory>

class CollabHostService;
class LanguageService;
class StickerPackService;

/// Документ чата сервиса (xtype collab-chat).
///
/// Сам чат — виджет библиотеки `Libs/CollabChat`; документ связывает его с
/// сетевым слоем: передаёт хранилище поверх журнала коллаборации, тему,
/// подсветку и открытие внешнего редактора длинного сообщения.
class CollabChatDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabChatDocument(CollabHostService* host,
		const QString& chatId, const QString& serviceId = {},
		LanguageService* languages = nullptr, QWidget* parent = nullptr);
	~CollabChatDocument() override;

	void setStickerService(StickerPackService* service);
	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
