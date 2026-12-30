#pragma once

/// Кроссплатформенные возможности UI чата: позволяют текстовому MVP отключить
/// вложения, стикеры, внешний редактор и правку/удаление без #ifdef по ОС.
struct ChatFeatures {
  bool attachments = true;       // меню вложений «＋» файлы/медиа, DnD и вставка картинок/файлов как вложений
  bool stickers = true;          // вкладка и отправка стикеров в пикере, stickerSubmitted
  bool emoji = true;             // unicode-эмодзи в пикере (обычный текст; можно оставить и в textOnlyMvp)
  bool externalEditor = true;    // пункт/кнопка открытия черновика во внешнем редакторе («Редактировать» в глиф/плюс меню)
  bool editDelete = true;        // контекстное меню правки/удаления сообщений истории и editRequested для правки

  bool operator==(const ChatFeatures&) const = default;

  static ChatFeatures textOnlyMvp() {
    ChatFeatures f;
    f.attachments = false;
    f.stickers = false;
    f.externalEditor = false;
    f.editDelete = false;
    return f;
  }
};
