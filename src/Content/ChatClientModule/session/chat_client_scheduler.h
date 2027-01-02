#pragma once

#include <QObject>
#include <QtGlobal>

#include <functional>

class IChatScheduler {
public:
  using TaskHandle = quint64;

  virtual ~IChatScheduler() = default;
  virtual qint64 nowMs() const = 0;
  virtual TaskHandle schedule(int delayMs, std::function<void()> callback) = 0;
  virtual void cancel(TaskHandle handle) = 0;
};

class QtChatScheduler final : public IChatScheduler {
public:
  explicit QtChatScheduler(QObject* timerParent);
  ~QtChatScheduler() override;

  qint64 nowMs() const override;
  TaskHandle schedule(int delayMs, std::function<void()> callback) override;
  void cancel(TaskHandle handle) override;

private:
  class Private;
  std::unique_ptr<Private> d;
};
