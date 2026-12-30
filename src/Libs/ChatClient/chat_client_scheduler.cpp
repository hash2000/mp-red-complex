#include "chat_client_scheduler.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QTimer>

#include <memory>
#include <utility>

class QtChatScheduler::Private {
public:
  QPointer<QObject> timerParent;
  QElapsedTimer elapsed;
  QHash<TaskHandle, QPointer<QTimer>> timers;
  TaskHandle nextHandle = 1;
};

QtChatScheduler::QtChatScheduler(QObject* timerParent)
  : d(std::make_unique<Private>()) {
  d->timerParent = timerParent;
  d->elapsed.start();
}

QtChatScheduler::~QtChatScheduler() {
  const auto handles = d->timers.keys();
  for (const TaskHandle handle : handles) {
    cancel(handle);
  }
}

qint64 QtChatScheduler::nowMs() const {
  return d->elapsed.elapsed();
}

IChatScheduler::TaskHandle QtChatScheduler::schedule(int delayMs,
  std::function<void()> callback) {
  TaskHandle handle = d->nextHandle++;
  if (handle == 0) {
    handle = d->nextHandle++;
  }
  auto callbackHolder = std::make_shared<std::function<void()>>(std::move(callback));
  auto* timer = new QTimer(d->timerParent.data());
  timer->setSingleShot(true);
  QObject::connect(timer, &QTimer::timeout, timer, [this, handle, timer, callbackHolder]() {
    if (!d) {
      return;
    }
    d->timers.remove(handle);
    timer->stop();
    timer->deleteLater();
    if (*callbackHolder) {
      (*callbackHolder)();
    }
  });
  d->timers.insert(handle, timer);
  timer->start(qMax(0, delayMs));
  return handle;
}

void QtChatScheduler::cancel(TaskHandle handle) {
  if (handle == 0) {
    return;
  }
  const auto it = d->timers.find(handle);
  if (it == d->timers.end()) {
    return;
  }
  QPointer<QTimer> timer = it.value();
  d->timers.erase(it);
  if (timer) {
    timer->stop();
    timer->deleteLater();
  }
}
