#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Чат сервиса в стиле Discord: список сообщений и поле ввода.
class CollabChatWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabChatWidget(CollabHostService* host, const QString& serviceId,
		const QString& chatId = {}, QWidget* parent = nullptr);
	~CollabChatWidget() override;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);

private:
	void sendMessage();
	void shareChat();

	class Private;
	std::unique_ptr<Private> d;
};
