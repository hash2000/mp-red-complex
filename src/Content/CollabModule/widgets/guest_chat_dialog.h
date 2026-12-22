#pragma once
#include "Libs/Net/net_types.h"

#include <QDialog>

class CollabHostService;
class QLineEdit;
class QPlainTextEdit;

/// Небольшой прямой чат с гостем до входа в лобби.
class GuestChatDialog final : public QDialog {
	Q_OBJECT

public:
	explicit GuestChatDialog(CollabHostService* host, const PeerId& peer,
		const QString& title, QWidget* parent = nullptr);
	void addIncoming(const QString& author, const QString& text);

private:
	void sendMessage();
	void appendMessage(const QString& author, const QString& text);

	CollabHostService* host = nullptr;
	PeerId peer;
	QPlainTextEdit* transcript = nullptr;
	QLineEdit* input = nullptr;
};
