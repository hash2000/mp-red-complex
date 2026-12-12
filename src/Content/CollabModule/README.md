# CollabModule

Совместная работа поверх `CollabService`: текст и доска. Сетевой слой общий,
локальное состояние документов хранится отдельно.

## Состав

- `services/collab_service.*` — транспорт `GnsPeerTransport`, общие
  `TextReplica`/`WhiteboardReplica`, сессии пиров и presence.
- `documents/collab_text_document.*` — документ `collab-text`; внутри
  `CollabTextWidget` превращает непрерывный diff в CRDT-операции.
- `documents/collab_whiteboard_document.*` — документ `collab-whiteboard`.
  Содержит ленту, сохранение в отдельную базу типа `board` или буфер,
  `CollabWhiteboardWidget` с `BoardView`. Карточки, заголовки, связи,
  undo/redo и контент карточек реализованы в `Libs/Board` и этом модуле.
- `widgets/collab_whiteboard_widget.*` — виджет доски: `BoardView` плюс
  подписка на `CollabService::boardChanged`. Кнопка «контент» карточки-заголовка
  открывает стандартный `NewDocumentDialog` с тегом `buffer-editor`; редактор работает
  через общий `ContextBuffer` `data`, и при сохранении текст возвращается в
  карточку.
- `widgets/board_card_dialog.*` — создание простой карточки, карточки-заголовка
  и линии.
- `storage/board_*` — `IBoardStorage`, база на доску и буфер контекста.
- `services/board_recent_files_service.*` — недавние доски.
- `commands/collab_command.*` — команда `collab`.

## Ограничения

- Синхронизация элементов доски с пирами пока не реализована: сетевые штрихи
  `WhiteboardReplica` сохранены в сервисе, но `Board` их не передаёт.
- Доска хранится локально; общий доступ к документам — следующий этап.
