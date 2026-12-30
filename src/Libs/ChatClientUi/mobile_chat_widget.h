#pragma once

#include <QWidget>

#include <memory>

class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QComboBox;

class ChatClientUiController;
class ChatWidget;

/// Четырёхэкранный компактный интерфейс чата (вход, подключение к серверу,
/// список комнат, комната) с постоянной нижней областью статуса и предупреждений.
class MobileChatWidget : public QWidget {
  Q_OBJECT

public:
  explicit MobileChatWidget(ChatClientUiController* controller,
    QWidget* parent = nullptr);
  ~MobileChatWidget() override;

  QStackedWidget* stackWidget() const;
  ChatWidget* chatWidget() const;
  QWidget* pageWidget(int index) const;

  QLabel* statusLabel() const;
  QLabel* outboxStatusLabel() const;
  QLabel* errorStatusLabel() const;
  QLabel* historyGapLabel() const;
  QLabel* insecureBanner() const;

  QWidget* seedBackupBox() const;
  QLabel* seedWordsLabel() const;
  QPushButton* seedBackupContinueButton() const;
  QPushButton* backToRoomListButton() const;
  QListWidget* roomListWidget() const;
  QLabel* roomTitleLabel() const;
  QLabel* roomOutboxLabel() const;
  QLabel* roomSendErrorLabel() const;

  QLineEdit* serverHostEdit() const;
  QSpinBox* serverPortSpin() const;
  QComboBox* tlsModeCombo() const;
  QLineEdit* roomPasswordEdit() const;
  QPushButton* connectButton() const;
  QPushButton* serverBackToRoomsButton() const;
  QPlainTextEdit* connectionLogView() const;
  QLabel* logFilePathLabel() const;
  QPushButton* openLogButton() const;

private:
  void openLogDialog();
  class Private;
  std::unique_ptr<Private> d;
};
