#include "Content/CollabModule/widgets/guest_chat_dialog.h"
#include "Content/CollabModule/services/collab_host_service.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

GuestChatDialog::GuestChatDialog(CollabHostService* host, const PeerId& peer,
	const QString& title, QWidget* parent)
	: QDialog(parent)
	, host(host)
	, peer(peer) {
	setWindowTitle(title);
	setModal(false);
	auto* layout = new QVBoxLayout(this);
	auto* hint = new QLabel(QStringLiteral(
		"Сообщения видны только вам и этому подключению. "
		"История не сохраняется."), this);
	hint->setWordWrap(true);
	layout->addWidget(hint);
	transcript = new QPlainTextEdit(this);
	transcript->setReadOnly(true);
	transcript->setMinimumHeight(180);
	layout->addWidget(transcript, 1);
	auto* row = new QHBoxLayout();
	input = new QLineEdit(this);
	input->setPlaceholderText(QStringLiteral("Сообщение…"));
	auto* send = new QPushButton(QStringLiteral("Отправить"), this);
	row->addWidget(input, 1);
	row->addWidget(send);
	layout->addLayout(row);
	connect(send, &QPushButton::clicked, this, &GuestChatDialog::sendMessage);
	connect(input, &QLineEdit::returnPressed, this, &GuestChatDialog::sendMessage);
	if (host) {
		connect(host, &CollabHostService::guestChatMessageReceived, this,
			[this, peer](const PeerId& from, const QString& author,
				const QString& text, qint64) {
				if (from == peer) {
					appendMessage(author, text);
				}
			});
	}
	resize(460, 320);
}

void GuestChatDialog::sendMessage() {
	if (!host) {
		return;
	}
	const QString text = input->text().trimmed();
	if (text.isEmpty()) {
		return;
	}
	QString error;
	if (!host->sendGuestChat(peer, text, &error)) {
		appendMessage(QStringLiteral("Система"),
			QStringLiteral("Не отправлено: %1").arg(error));
		return;
	}
	appendMessage(QStringLiteral("Вы"), text);
	input->clear();
}

void GuestChatDialog::appendMessage(const QString& author, const QString& text) {
	transcript->appendPlainText(QStringLiteral("[%1] %2: %3")
		.arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")),
			author, text));
}

void GuestChatDialog::addIncoming(const QString& author, const QString& text) {
	appendMessage(author, text);
}
