#include <QtTest/QtTest>

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QImage>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#include <memory>

#include "Libs/ChatWidgets/chat_entry_builder.h"
#include "Libs/ChatWidgets/chat_features.h"
#include "Libs/ChatWidgets/chat_input.h"
#include "Libs/ChatWidgets/chat_widget.h"
#include "Libs/ChatWidgets/collab_chat_message.h"
#include "Libs/Feed/model/feed_model.h"

class TestChatWidgets : public QObject {
  Q_OBJECT

private:
  static QStringList collectPlusMenuActions(ChatInput* input, bool* opened = nullptr) {
    QStringList names;
    bool ran = false;
    QTimer::singleShot(50, [&]() {
      auto* menu = input->findChild<QMenu*>(QStringLiteral("ChatInputPlusMenu"));
      if (!menu) {
        return;
      }
      ran = true;
      for (const auto* action : menu->actions()) {
        if (!action->isSeparator() && action->isVisible()) {
          names.append(action->objectName());
        }
      }
      menu->close();
    });
    auto* button = input->findChild<QToolButton*>(QStringLiteral("ChatInputMenuButton"));
    if (button) {
      button->click();
    }
    if (opened) {
      *opened = ran;
    }
    return names;
  }

private slots:
  void defaultFeaturesKeepDesktopUi() {
    ChatWidget widget;
    QVERIFY(widget.features() == ChatFeatures{});
    ChatInput* input = widget.inputWidget();
    QVERIFY(input != nullptr);
    QVERIFY(input->features() == ChatFeatures{});
    auto* emojiButton = input->findChild<QToolButton*>(QStringLiteral("ChatInputEmojiButton"));
    QVERIFY(emojiButton != nullptr);
    QVERIFY(emojiButton->isVisibleTo(input));

    bool opened = false;
    const QStringList actions = collectPlusMenuActions(input, &opened);
    QVERIFY(opened);
    QVERIFY(actions.contains(QStringLiteral("ChatMenuInsertImage")));
    QVERIFY(actions.contains(QStringLiteral("ChatMenuInsertVideo")));
    QVERIFY(actions.contains(QStringLiteral("ChatMenuAddFile")));
    QVERIFY(actions.contains(QStringLiteral("ChatMenuExternalEdit")));

    widget.setEditMode(true);
    QVERIFY(widget.isEditMode());
    widget.setEditMode(false);
  }

  void textOnlyMvpHidesMenuItemsAndButtons() {
    ChatInput input;
    input.setFeatures(ChatFeatures::textOnlyMvp());
    QVERIFY(input.features().emoji);
    QVERIFY(!input.features().attachments);
    QVERIFY(!input.features().stickers);
    QVERIFY(!input.features().externalEditor);
    QVERIFY(!input.features().editDelete);

    auto* emojiButton = input.findChild<QToolButton*>(QStringLiteral("ChatInputEmojiButton"));
    QVERIFY(emojiButton != nullptr);
    QVERIFY(emojiButton->isVisibleTo(&input));

    bool opened = false;
    const QStringList actions = collectPlusMenuActions(&input, &opened);
    QVERIFY(opened);
    QVERIFY(!actions.contains(QStringLiteral("ChatMenuInsertImage")));
    QVERIFY(!actions.contains(QStringLiteral("ChatMenuInsertVideo")));
    QVERIFY(!actions.contains(QStringLiteral("ChatMenuAddFile")));
    QVERIFY(!actions.contains(QStringLiteral("ChatMenuExternalEdit")));
    QVERIFY(actions.contains(QStringLiteral("ChatMenuEmojiSticker")));
    QVERIFY(actions.contains(QStringLiteral("ChatMenuPaste")));
    QVERIFY(actions.contains(QStringLiteral("ChatMenuClear")));

    ChatFeatures onlyStickers = ChatFeatures::textOnlyMvp();
    onlyStickers.stickers = true;
    onlyStickers.emoji = false;
    input.setFeatures(onlyStickers);
    QVERIFY(emojiButton->isVisibleTo(&input));

    ChatFeatures none = ChatFeatures::textOnlyMvp();
    none.emoji = false;
    input.setFeatures(none);
    QVERIFY(!emojiButton->isVisibleTo(&input));
    input.openEmojiStickerPicker();
    QVERIFY(input.findChild<QDialog*>(QStringLiteral("ChatEmojiStickerPicker")) == nullptr);
  }

  void textOnlyMvpBlocksAttachmentsAndPaste() {
    ChatInput input;
    input.setFeatures(ChatFeatures::textOnlyMvp());
    QVERIFY(!input.insertFileMedia(QStringLiteral("/tmp/x.png")));
    QCOMPARE(input.addFileAttachments({ QStringLiteral("/tmp/a.png"),
      QStringLiteral("/tmp/b.mp4") }), 0);
    input.insertMediaMarkdown(QStringLiteral("![x](media:abc)"));
    QCOMPARE(input.attachmentCount(), 0);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filePath = dir.filePath(QStringLiteral("real.png"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("png");
    file.close();

    auto mime = std::make_unique<QMimeData>();
    mime->setUrls({ QUrl::fromLocalFile(filePath) });
    QVERIFY(!input.canDropMedia(mime.get()));
    QVERIFY(!input.dropMedia(mime.get()));
    QCOMPARE(input.attachmentCount(), 0);

    QClipboard* clipboard = QGuiApplication::clipboard();
    QVERIFY(clipboard != nullptr);
    auto bothMime = std::make_unique<QMimeData>();
    bothMime->setText(QStringLiteral("hello plain"));
    bothMime->setImageData(QImage(16, 16, QImage::Format_RGB32));
    clipboard->setMimeData(bothMime.release());
    QVERIFY(input.canPasteFromClipboard());
    QVERIFY(input.pasteFromClipboard());
    QCOMPARE(input.attachmentCount(), 0);
    QVERIFY(input.text().contains(QStringLiteral("hello plain")));

    clipboard->setImage(QImage(16, 16, QImage::Format_RGB32));
    clipboard->setText(QString());
    QVERIFY(!input.canPasteFromClipboard());
    QVERIFY(!input.pasteFromClipboard());
    QCOMPARE(input.attachmentCount(), 0);
    clipboard->clear();

    input.setFeatures(ChatFeatures{});
    QVERIFY(input.insertFileMedia(filePath));
    QCOMPARE(input.attachmentCount(), 1);
  }

  void textOnlyMvpEmojiPickerHasNoStickers() {
    ChatInput input;
    int loaderCalls = 0;
    input.setStickerPacksLoader([&loaderCalls]() {
      ++loaderCalls;
      ChatStickerPackChoice pack;
      pack.id = QStringLiteral("p1");
      pack.name = QStringLiteral("pack");
      ChatStickerChoice choice;
      choice.name = QStringLiteral("s1");
      choice.token = QStringLiteral(":pack/s1:");
      pack.stickers.append(choice);
      return QVector<ChatStickerPackChoice>{ pack };
    });

    input.setFeatures(ChatFeatures::textOnlyMvp());
    QSignalSpy stickerSpy(&input, &ChatInput::stickerSendRequested);
    input.openEmojiStickerPicker();
    auto* picker = input.findChild<QDialog*>(QStringLiteral("ChatEmojiStickerPicker"));
    QVERIFY(picker != nullptr);
    auto* tabs = picker->findChild<QTabWidget*>();
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 1);
    QCOMPARE(tabs->tabText(0), QStringLiteral("Эмодзи"));
    QCOMPARE(loaderCalls, 0);
    QVERIFY(picker->findChild<QComboBox*>(QStringLiteral("ChatStickerPackCombo")) == nullptr);
    QVERIFY(picker->findChild<QPushButton*>(QStringLiteral("ChatStickerManageButton")) == nullptr);
    for (auto* button : picker->findChildren<QToolButton*>()) {
      QVERIFY(button->property("chatStickerToken").toString().isEmpty());
    }

    QToolButton* emojiButton = nullptr;
    for (auto* button : picker->findChildren<QToolButton*>()) {
      if (!button->property("chatEmoji").toString().isEmpty()) {
        emojiButton = button;
        break;
      }
    }
    QVERIFY(emojiButton != nullptr);
    emojiButton->click();
    QCOMPARE(stickerSpy.count(), 0);
    QVERIFY(!input.text().isEmpty());

    input.setFeatures(ChatFeatures{});
    input.openEmojiStickerPicker();
    QDialog* fullPicker = nullptr;
    for (auto* dialog : input.findChildren<QDialog*>()) {
      if (dialog->objectName() == QLatin1String("ChatEmojiStickerPicker") && dialog->isVisible()) {
        fullPicker = dialog;
      }
    }
    QVERIFY(fullPicker != nullptr);
    auto* fullTabs = fullPicker->findChild<QTabWidget*>();
    QVERIFY(fullTabs != nullptr);
    QCOMPARE(fullTabs->count(), 2);
    QCOMPARE(loaderCalls, 1);
    fullPicker->close();
  }

  void textOnlyMvpEditModeBlockedAndDynamicSwitch() {
    ChatWidget widget;
    widget.setFeatures(ChatFeatures::textOnlyMvp());
    widget.setEditMode(true);
    QVERIFY(!widget.isEditMode());

    QSignalSpy editSpy(&widget, &ChatWidget::editRequested);
    emit widget.inputWidget()->editRequested(QStringLiteral("draft"));
    QCOMPARE(editSpy.count(), 0);

    widget.setFeatures(ChatFeatures{});
    widget.setEditMode(true);
    QVERIFY(widget.isEditMode());
    emit widget.inputWidget()->editRequested(QStringLiteral("draft2"));
    QCOMPARE(editSpy.count(), 1);
    widget.setEditMode(false);

    widget.setFeatures(ChatFeatures::textOnlyMvp());
    widget.setEditMode(true);
    QVERIFY(!widget.isEditMode());
  }

  void textOnlyMvpFeedModelWorks() {
    ChatWidget widget;
    widget.setFeatures(ChatFeatures::textOnlyMvp());
    Feed::Model model;
    widget.setModel(&model);
    QCOMPARE(widget.model(), &model);

    CollabChatMessage message;
    message.id = QStringLiteral("m1");
    message.author = QStringLiteral("u1");
    message.authorName = QStringLiteral("User");
    message.text = QStringLiteral("Привет, MVP");
    message.timestampMs = 1000;

    Feed::Entry entry;
    entry.id = message.id;
    entry.sequence = 1;
    entry.data = QVariant::fromValue(message);
    QVERIFY(model.append(entry));
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.entries().size(), 1);
    QCOMPARE(model.entries().constFirst().data.value<CollabChatMessage>().text,
      message.text);
    QCOMPARE(widget.model()->count(), 1);
    widget.refresh();
    QVERIFY(widget.model() != nullptr);
  }
};

QTEST_MAIN(TestChatWidgets)
#include "test_chat_features.moc"
