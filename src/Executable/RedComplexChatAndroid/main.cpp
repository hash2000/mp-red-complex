#include "Libs/ChatClientUi/chat_client_ui_controller.h"
#include "Libs/ChatClientUi/mobile_chat_widget.h"
#include "Libs/UserAuth/user_auth_service.h"

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QPalette>
#include <QDebug>
#include <QStyleFactory>

int main(int argc, char* argv[]) {
  QApplication app(argc, argv);

  QCoreApplication::setOrganizationName(QStringLiteral("Hash2000"));
  QCoreApplication::setApplicationName(QStringLiteral("red-complex-chat"));
  QGuiApplication::setApplicationDisplayName(QStringLiteral("RedComplex Chat"));

  app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
  app.setFont(QFontDatabase::systemFont(QFontDatabase::GeneralFont));

  QPalette palette;
  palette.setColor(QPalette::Window, QColor(QStringLiteral("#1f2227")));
  palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#e8eaed")));
  palette.setColor(QPalette::Base, QColor(QStringLiteral("#17191d")));
  palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#262a31")));
  palette.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#262a31")));
  palette.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#e8eaed")));
  palette.setColor(QPalette::Text, QColor(QStringLiteral("#e8eaed")));
  palette.setColor(QPalette::Button, QColor(QStringLiteral("#2f3540")));
  palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#e8eaed")));
  palette.setColor(QPalette::BrightText, QColor(QStringLiteral("#ff8a80")));
  palette.setColor(QPalette::Link, QColor(QStringLiteral("#4a90e2")));
  palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#4a90e2")));
  palette.setColor(QPalette::HighlightedText, Qt::white);
  app.setPalette(palette);

  QFile styleFile(QStringLiteral(":/chat/style.qss"));
  if (styleFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
    app.setStyleSheet(QString::fromUtf8(styleFile.readAll()));
  } else {
    qWarning() << "Не удалось загрузить стиль из ресурса :/chat/style.qss";
  }

  app.setWindowIcon(QIcon(QStringLiteral(":/chat/icon.png")));

  const QString dataRoot = UserAuthService::defaultRootDir();
  if (!QDir().mkpath(dataRoot)) {
    qWarning() << "Не удалось создать каталог данных приложения:" << dataRoot;
  }
  const QString storeDir = QDir(dataRoot).filePath(QStringLiteral("chat-db"));
  if (!QDir().mkpath(storeDir)) {
    qWarning() << "Не удалось создать каталог базы чата:" << storeDir;
  }

  ChatClientUiDeps deps;
  deps.authRootDir = dataRoot;
  deps.storeDir = storeDir;

  ChatClientUiController controller(deps);
  MobileChatWidget window(&controller);
  window.setWindowTitle(QStringLiteral("RedComplex Chat"));

  if (QGuiApplication::platformName() == QLatin1String("android")) {
    window.showMaximized();
  } else {
    window.resize(420, 780);
    window.show();
  }

  return app.exec();
}
