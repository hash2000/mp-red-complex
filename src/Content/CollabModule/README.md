# CollabModule

Совместные документы поверх `Libs/Net` и `Libs/Collab`.

## Команды

```text
collab action=host, port=48630, password=secret
collab action=join, address=192.168.1.10:48630, password=secret
collab action=leave
collab action=status

documents action=create, target=collab-text, id=notes
documents action=create, target=collab-whiteboard, id=board
```

`host` требует авторизованный профиль: из `UsersService` берутся карточка,
имя и подпись транскрипта. `join` подключается к хосту по адресу; `peerId`
пира узнаётся из рукопожатия.

## Устройство

- `services/collab_service.*` — транспорт `GnsPeerTransport`, общие
  `TextReplica`/`WhiteboardReplica`, сессии пиров и presence.
- `documents/collab_text_document.*` — документ `collab-text`; внутри
  `CollabTextWidget` превращает непрерывный diff в CRDT-операции.
- `documents/collab_whiteboard_document.*` — документ `collab-whiteboard`;
  `CollabWhiteboardWidget` рисует штрихи мышью и удалённые фигуры.
- `commands/collab_command.*` — команда `collab`.

## Ограничения

- Текст и свободные штрихи; картинки, видео, чат и звонки — следующие шаги.
- Состояние живёт в памяти сессии, без файлового сохранения.
- `collab join` использует прямой адрес/GNS; интернет-режим включается в
  `TransportConfig` (`enableP2P`/релей) на уровне сервиса позже.
