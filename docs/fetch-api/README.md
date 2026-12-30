# FetchApi

`FetchApi` — модуль выполнения REST-запросов: аналог Postman внутри приложения.
Он даёт документ с редактором запроса и просмотром ответа, консольную команду
`fetch-api` и сервис, которым могут пользоваться другие модули.

Каталог модуля: `src/Content/FetchApiModule/`.

Все начальные данные запроса берутся из **переменных контекста**, а результат
запроса записывается обратно в контекст. Это позволяет готовить запрос
командой, открывать документ с уже заполненными полями и связывать FetchApi
с другими документами через `CommandContext`.

## 1. Состав модуля

| Часть | Назначение |
|---|---|
| `models/fetch_api_types.h` | HTTP-метод, тип обработчика, политика TLS, имена переменных, разбор пар «имя → значение» |
| `models/fetch_opt.h` | `FetchApiOpt` — параметры запроса, тайм-ауты и сборка `QNetworkRequest` |
| `models/fetch_api_result.h` | `FetchApiResult` — результат запроса и запись его в контекст |
| `models/fetch_api_header.h` | `FetchApiHeader` — известный HTTP-заголовок и стандартный набор |
| `services/fetch_service.h` | `FetchApiService` — выполнение запросов, TLS, тайм-ауты, ошибки |
| `services/fetch_api_headers_service.h` | `FetchApiHeadersService` — справочник заголовков в базе `fetch_api` |
| `documents/fetch_api_document.h` | документ: связывает виджет с контекстом |
| `documents/fetch_api_document_metadata.h` | метаданные документа для диалога создания |
| `widgets/fetch_api_widget.h` | самостоятельный виджет-редактор (не знает о контексте); ответ — text-editor |
| `widgets/fetch_header_dialog.h` | диалог известных заголовков для кнопки «+» |
| `commands/fetch_api_cmd.h` | консольная команда `fetch-api` |
| `tests/test_fetch_api.cpp` | `TestFetchApi` |

Слои не перемешиваются: модель не знает о Qt-сети, сервис — о контекстах,
виджет — о документе. Контекст связывает всё через документ и команду.
Для текстовых полей модуль использует общий `PagedTextEditor` (text-editor):
ответ показывается с подсветкой по `Content-Type`, а параметры и заголовки
имеют текстовый вид в том же редакторе.

## 2. `FetchApiOpt` — параметры запроса

```cpp
FetchApiOpt options("https://api.example.com/v1/items");
options.setMethod(FetchApiMethod::Post);            // либо setMethod("post")
options.setBodyText(R"({"name":"x"})");
options.setParametersFormatted("page=2; size=10");  // query
options.setHeadersFormatted("X-Test: 1");
options.setSslPolicy(FetchApiSslPolicy::TrustCustomCa);
options.loadCustomCaFromFile("C:/certs/ca.pem");
options.setHandler(FetchApiHandlerType::Rest);
options.setTimeoutMs(15000);          // -1 — умолчание сервиса, 0 — бесконечно
options.setConnectionTimeoutMs(5000); // отдельно от ожидания ответа
options.setVerbose(true);             // подробный лог запроса

QNetworkRequest request = options.request();
```

`request()` каждый раз собирает новое представление:

- адрес без схемы получает `https://`;
- query-параметры добавляются через `QUrlQuery` (пустые значения сохраняются);
- заголовки переносятся как raw headers;
- если тело непустое и `Content-Type` не задан, ставится `application/json`
  для JSON-тела и `text/plain; charset=utf-8` для остального;
- при политике `TrustCustomCa` в SSL-конфигурацию запроса подставляются только
  переданные CA-сертификаты;
- `timeoutMs >= 0` превращается в `QNetworkRequest::setTransferTimeout()`;
  `0` явно отключает тайм-аут ответа (ждать бесконечно), `-1` оставляет
  значение сервиса. Тайм-аут подключения в `QNetworkRequest` не переносится:
  его обслуживает сервис отдельным таймером.

`requestJson()` возвращает собранный запрос компактным JSON (метод, итоговый
`url` с query, заголовки, параметры, тело, тайм-ауты) — его документ и команда
пишут в переменную `request`. `describeRequest()` — текстовое описание для
подробного лога (`verbose`).

Вспомогательный разбор пар понимает три формы:

```text
Content-Type: application/json      # по строке на пару
a=1; b=2                            # через ;
?page=2&size=10                     # query-строка
```

В текстовом виде редактора пар имя может содержать точку и индексы массива:
`webarray[0].webvalue: value`. Это имя уходит в query/headers как есть.

## 3. `FetchApiResult` — результат

Результат один и для успеха, и для ошибки, поэтому у вызывающей стороны нет
двух веток:

| Поле | Значение |
|---|---|
| `failed` | сеть, TLS, тайм-аут, отмена или HTTP >= 400 |
| `cancelled` | `true`, если запрос прерван через `cancelRequest()`/`cancelAll()`; тогда `failed` тоже `true`, а `errorString` — `Запрос отменён` |
| `statusCode`, `statusText` | код и причина HTTP; 0 — ответа нет |
| `data` | тело ответа (`QByteArray`) |
| `headers` | заголовки ответа (`QHttpHeaders`) |
| `errorCode`, `errorString` | ошибка транспорта и текст для пользователя |
| `elapsedMs`, `size` | время и размер |
| `url` | фактический адрес (после редиректов) |

`isSuccess()` — 2xx без ошибки транспорта, `isHttpError()` — код >= 400.
`text()` декодирует тело по `charset` из `Content-Type` (без него — UTF-8),
`mimeType()` отдаёт mime-тип без параметров, `charset()` — кодировку,
`contentType()`, `headersFormatted()` и `cookies()` — готовые представления
для интерфейса и контекста.

## 4. Переменные контекста

### Входные параметры запроса

| Переменная | Назначение |
|---|---|
| `title` | адрес запроса — **только ввод пользователя** (строка адреса); он же заголовок вкладки |
| `location` | собранный адрес запроса: `title` с query-параметрами из `params`; подсказка вкладки. Ответ и параметры `title` не меняют |
| `method` | `GET`, `POST`, `PUT`, `DELETE`, `PATCH`, `HEAD` (регистр не важен) |
| `body` | тело: строка, `<<text>>…<</text>>` или `<<json>>…<</json>>` |
| `params` (алиас `query`) | query-параметры в формате пар |
| `headers` | заголовки запроса в формате пар |
| `ssl-policy` | `strict`, `trust-custom-ca`, `ignore-errors` |
| `ssl-ca-file` | файл CA-сертификата (PEM/DER) для `trust-custom-ca` |
| `handler` | тип обработчика; сейчас только `rest` |
| `timeout-ms` | ожидание ответа, мс; `0` — бесконечно, `-1` — умолчание сервиса |
| `connection-timeout-ms` | ожидание подключения, мс; настраивается отдельно |
| `verbose` | `true` — выводить собранный запрос и заголовки ответа в лог |
| `content-type` | необязательный `Content-Type` запроса, если его нет в `headers` |
| `show-editor` | `true` — открыть тело ответа в text-editor через команду `documents` (необязательная функция) |

### Собранный запрос

| Переменная | Назначение |
|---|---|
| `request` | собранный запрос компактным JSON: `method`, `url` с query, `headers`, `params`, `body`, `timeout-ms`, `connection-timeout-ms`, `verbose` |

`request` пишется перед отправкой (и при правке полей) и не меняет `title`
(введённый адрес); `location` — его собранный вид с query-параметрами, который
всегда можно посмотреть или передать другой команде.

### Результат запроса

| Переменная | Назначение |
|---|---|
| `data` | контент ответа строкой, декодированный по `charset` (mime-тип — из `content-type`) |
| `content-type` | `Content-Type` ответа |
| `response-headers` | заголовки ответа, по строке на заголовок |
| `status-code` | код HTTP |
| `status-text` | причина HTTP («OK», «Not Found») |
| `error` | текст ошибки; пустая строка при успехе |
| `error-code` | код ошибки транспорта (0 при успехе) |
| `elapsed-ms` | время выполнения, мс |
| `size` | размер тела, байт |
| `response-url` | фактический адрес ответа (после редиректов) |
| `url` | устаревший алиас `response-url` (location он не обновляет) |
| `method` | метод выполненного запроса |

После записи результата документ и команда отправляют событие
**`fetch-api.complete`** — на него можно подписаться в соседнем документе.

> **Заголовки запроса и ответа — разные переменные.** `headers` — всегда
> заголовки запроса (их же читает параметр `headers` команды `fetch-api`);
> заголовки ответа пишутся в `response-headers`. Так двунаправленная связь
> «поле редактора ↔ переменная контекста» не подменяет запрос ответом.

> **`title` и `location` — разные имена одного документа.** `title` — то, что
> пользователь ввёл в строке адреса (и имя вкладки), `location` — собранный
> адрес с query-параметрами (и подсказка вкладки). Параметры добавляются в
> `location` при каждой сборке запроса; `title` они не меняют, поэтому
> собранные параметры не «залипают» в строке адреса. Адрес ответа после
> редиректов лежит в `response-url` и на `location` не влияет.

## 5. `FetchApiService`

```cpp
auto* service = controller->services()->get<FetchApiService>();
const bool started = service->execute(options,
    [](const FetchApiResult& result) { /* результат */ },
    [](qint64 received, qint64 total) { /* прогресс */ });
if (!started) {
    controller->printError(service->lastError());
}
```

Сервис принимает `Resources*` (значения по умолчанию) и создаёт
`QNetworkAccessManager` своим дочерним объектом. Владелец сервиса —
`ServicesRegistry`, поэтому родитель сервису не назначается.

Возможности:

- все методы `FetchApiMethod`; для `HEAD` используется `head()`, для
  `PUT`/`DELETE`/`PATCH` — `sendCustomRequest()`;
- политики TLS: `Strict` (ошибка не подавляется), `TrustCustomCa`
  (подавляются только ошибки для сертификатов из набора `FetchApiOpt`),
  `IgnoreErrors` (`ignoreSslErrors()`);
- тайм-аут ожидания ответа: `timeout-ms` модели (`0` — бесконечно), иначе
  `fetch-api.timeoutMs` (по умолчанию 30000 мс). Ограничение ставится через
  `QNetworkRequest::setTransferTimeout()`;
- тайм-аут подключения — отдельно: `connection-timeout-ms` модели (`0` —
  бесконечно), иначе `fetch-api.connectionTimeoutMs` (по умолчанию 10000 мс).
  Qt не умеет ограничивать только установление соединения, поэтому сервис
  держит свой `QTimer` и прерывает запрос до `requestSent`/первых метаданных;
  в результате — `Превышено время подключения`;
- `User-Agent` из `fetch-api.userAgent` (по умолчанию `RedComplex-FetchApi/1.0`);
- `verbose` модели: собранный запрос и заголовки ответа пишутся в лог
  (`qInfo()`), документ дополнительно печатает запрос в консоль;
- `lastError()` — причина синхронного отказа (пустой адрес, неизвестный
  обработчик, `trust-custom-ca` без сертификата);
- `pendingRequests()` — число активных запросов;
- `cancelRequest(requestId)` — прерывает конкретный запрос (`reply->abort()`),
  не трогая чужие запросы общего сервиса; `cancelAll()` помечает и прерывает
  все запросы сервиса. Для отменённых результатов `cancelled == true` и
  `errorMessage()` — `«Запрос отменён»`, а не текст тайм-аута;
- идентификатор запроса возвращается необязательным 4-м параметром
  `execute(options, onFinished, onProgress, &requestId)` и приходит в
  `result.requestId`.

Сигналы сервиса: `requestStarted`, `requestFinished`, `requestFailed`
(не испускается для отменённых запросов), `errorOccurred`, `downloadProgress`.

Запросы выполняются асинхронно через `QNetworkAccessManager` в цикле событий
потока, создавшего сервис (обычно GUI-поток): отдельного `QThread`/
`std::thread` сервис не создаёт. `BackgroundTaskRegistry` при этом не пул
потоков — он хранит задачи для индикатора статус-бара и передаёт намерение
отмены; его подключают документ и команда (см. ниже).

Ошибки «по общему принципу»: сервис заполняет `FetchApiResult` и `lastError()`,
команда и документ печатают их через `CommandController::printError()`.
HTTP-ответы 4xx/5xx считаются неуспешными, но тело и заголовки сохраняются.

## 6. Команда `fetch-api`

```text
fetch-api action=send, location="https://example.com/api"
fetch-api action=send, location="https://example.com/api", method=post,
          headers="Content-Type: application/json", body=<<json>>{"x":1}<</json>>
fetch-api action=get, location="https://example.com/api"
fetch-api action=send, location="https://self-signed.local", ssl-policy=trust-custom-ca,
          ssl-ca-file="C:/certs/ca.pem"
fetch-api action=show-ssl
```

- `action=send` — отправить запрос; `action=<метод>` — сокращённая запись
  (`action=get`, `action=post`, ...);
- `action=show-ssl` — таблица с поддержкой TLS, бэкендом, версиями OpenSSL и
  числом системных CA;
- `timeout-ms` / `connection-timeout-ms` задают тайм-ауты на один запрос
  (`0` — бесконечно);
- `verbose=true` печатает в консоль собранный запрос;
- результат пишется в ближайший документ-контекст, а если команду вызвали из
  консоли — в глобальный контекст, поэтому значения видны следующим командам;
  туда же пишется `request` — собранный запрос;
- `show-editor=true` открывает ответ в text-editor через штатную команду
  `documents` (документ получает переменную `data`);
- при ошибке команда печатает `printError()` и не прерывает консоль.

## 7. Документ и виджет

`FetchApiWidget` — самостоятельный редактор: он не знает о документе и его
состоянии. Он собирает `FetchApiOpt` из полей, выполняет запрос через сервис и
сообщает о завершении сигналами `requestStarted`, `requestFinished`,
`requestFailed`. В самом виджете остаются метод, адрес и вкладки запроса;
отправка и её параметры вынесены в документ.

Ответ выводится в text-editor `PagedTextEditor` в режиме только чтения:
текст декодируется по `charset` из `Content-Type`, язык подсветки выбирается по
mime-типу ответа (`setContentType`), без `Content-Type` — обычный текст.
Сервис подсветки документ передаёт виджету (`setLanguageService`) из реестра
сервисов. JSON показывается с отступами.

Вкладки `Headers`/`Params` имеют два вида: таблицу и текстовый. Текстовый вид —
тот же text-editor, формат `имя: значение` (по строке на параметр, `//` —
выключенный параметр, `<p>…</p>` — описание); имя может содержать `[0]` и
точки.

В заголовках кнопка «+» открывает диалог известных заголовков
(`FetchHeaderDialog`): список из базы `fetch_api`, отметка нужных и сохранение
своего заголовка в базу (см. §8).

`FetchApiDocument` — документ с контекстом:

1. сверху лента (`DocumentRibbon`) с кнопками **«Отправить»** (`📨`) и
   **«Отменить запрос»** (`✖`, `FetchCancelRequestButton`); по умолчанию
   лента развёрнута (сворачивается переключателем в правом углу), а отправить
   можно и `Ctrl+Enter`; параметры кнопки редактируются в панели «Свойства».
   Кнопка отмены активна только во время запроса. Дополнительная кнопка `✕`
   (`FetchCancelButton`) есть в строке состояния ответа рядом с индикатором
   прогресса — она видна и при свёрнутой ленте. Отмена показывает в статусе
   «Отменено», сохраняет прежнее тело ответа в редакторе и не печатает
   красную ошибку в консоль (в переменную `error` пишется `Запрос отменён`).
   Во время запроса документ регистрирует в
   `context->commandController()->backgroundTasks()` задачу
   `fetch-api.<uuid>` (`cancelable = true`, прогресс из `downloadProgress`),
   завершает её (`endTask`) по `requestFinished`/`requestFailed` и при
   закрытии документа. Сигнал реестра `taskCancelRequested` вызывает
   `FetchApiWidget::cancelRequest()` — так запрос можно отменить и кнопкой `✕`
   в панели фоновых задач статус-бара. Закрытие документа также прерывает
   его активный сетевой запрос;
2. при привязке контекста читает входные переменные и заполняет редактор;
3. при правке полей запроса сразу записывает параметры редактора в контекст
   (`title` — введённый адрес, `location` — собранный адрес с query, `method`,
   `body`, `params`, `headers`, `ssl-policy`, `handler`, `timeout-ms`,
   `connection-timeout-ms`, `verbose`, `request`) — и наоборот,
   изменение этих переменных обновляет поля (двунаправленная связь, см.
   `DocumentWidget::applyDocumentVariable`/`setDocumentVariable`);
4. после ответа вызывает `FetchApiResult::applyToContext()` (`data`,
   `content-type`, `response-headers`, `status-code`, `response-url`, ...) и
   отправляет `fetch-api.complete`;
5. ошибки печатает в консоль, панель свойств показывает статус, время и размер;
   при `verbose` — печатает собранный запрос.

Параметры кнопки «Отправить» — группа свойств `request`
(«Параметры отправки»):

| Свойство | Значение |
|---|---|
| `handler` — «Тип запроса» | обработчик запроса; сейчас только `REST` |
| `ssl-policy` — «Политика TLS» | `Strict`, `Trust custom CA`, `Ignore errors` |
| `ssl-ca-file` — «Файл CA-сертификата» | `PEM`/`DER`-файл для `Trust custom CA` |
| `timeout-ms` — «Тайм-аут ответа, мс» | `0` — бесконечно, `-1` — умолчание приложения |
| `connection-timeout-ms` — «Тайм-аут подключения, мс» | настраивается отдельно |
| `verbose` — «Подробный лог запросов» | выводить запрос и ответ в лог |

Значок свойств в правом нижнем углу кнопки «Отправить» раскрывает эту группу
в панели «Свойства» (`showProperties("request")`). Изменения сразу попадают
в переменные контекста, поэтому запрос можно восстановить после перезапуска.

Состав переменных, которые считаются состоянием документа, задают метаданные
типа — `FetchApiDocumentMetadata::variables()`: `title` (введённый адрес),
`location` (вычисляемый собранный адрес), `method`, `body`, `params`,
`headers`, `ssl-policy`, `ssl-ca-file`, `handler`, `timeout-ms`,
`connection-timeout-ms`, `verbose`. Набор восстановления
(`restoreVariables()`) — `title`, `method`, `headers`, `params`, `body-mode`,
`body`, `body-form`, `body-multipart`, `timeout-ms`, `connection-timeout-ms`,
`ssl-policy`, `verbose`, `handler`: именно эти параметры по умолчанию
отмечаются при сохранении в узел SystemRouter и восстанавливаются при запуске
узла. `location` и результат ответа в набор не входят; `location` документ
собирает сам из `title` и `params` (и пересчитывает при их изменении через
контекст), подсказка вкладки — `location`, а не адрес ответа.

Внешний редактор тела запроса/ответа (`buffer-editor` в `NewDocumentDialog`, например
`text-editor`) получает параметры переменными контекста `language` (фактический язык
с учётом «Авто» и `Content-Type`) и `editor.font-size`, `editor.word-wrap`,
`editor.line-numbers`, `editor.folding`. При редактировании тела запроса он
подключается к общему буферу `data` контекста fetch-api и по событию
`document.save.complete` возвращает в запрос текст буфера и настройки редактора
(включая `language`). Открытие тела как отдельного документа (`linked = false`)
создаёт независимую копию без общего буфера: текст передаётся в `data` и сохранение
обновляет переменную `data`.

Для встроенных редакторов запроса и ответа в панели свойств есть группы
«Параметры редактора запроса» и «Параметры редактора ответа» (перенос строк,
размер шрифта, ширина табуляции; у ответа ещё номера строк). Значения по
умолчанию берутся из `documents.text.*`; изменения применяются сразу, а
изменение общих `documents.text.font.size`/`font.family` сразу меняет шрифт
обоих встроенных редакторов. Запросы из консольной команды `fetch-api` тоже
регистрируются в `BackgroundTaskRegistry` (`fetch-api.cmd.<uuid>`) и отменяются
из панели фоновых задач; при отмене команда выводит предупреждение вместо
ошибки и не открывает пустой редактор ответа.

Возможности редактора:

- метод и адрес, тип обработчика — в свойствах; длинный адрес не растягивает
  окно;
- вкладки `Body`, `Headers`, `Params`, `Auth`;
- `Auth`: без авторизации, `Basic` (`Authorization: Basic base64(логин:пароль)`),
  `Bearer token` (`Authorization: Bearer <токен>`), `API key`
  (заголовок или query-параметр);
- политика TLS и файл CA-сертификата для `Trust custom CA` — в свойствах;
- ответ: `Body` (text-editor с подсветкой по `Content-Type` и кодировкой из
  `charset`), `Headers`, `Cookies` (разобранные `Set-Cookie`), статус, время,
  размер и индикатор загрузки.

Документ создаётся командой:

```text
documents action=create, target=fetch-api, id=api,
          location="https://api.example.com/v1/items", method=get
```

## 8. Справочник заголовков в базе `fetch_api`

Тип базы `fetch_api` (`Configurations/database_types/fetch_api.yaml`) хранит не
только дерево запросов: вторая миграция `Add known headers` создаёт таблицу
`headers` и сеет стандартный набор (`Accept`, `Content-Type`, `Authorization`,
`User-Agent`, `X-API-Key`, …). Поля: `name` (ключ), `value`, `description`,
`builtin` (1 — стандартный из миграции, 0 — добавленный пользователем).

`FetchApiHeadersService` (`services/fetch_api_headers_service.*`):

- `headers()` — список из таблицы, отсортированный по имени; если база
  недоступна (нет профиля, тип не объявлен), возвращается
  `FetchApiHeaders::standard()` — тот же набор из кода;
- `save(header)` — добавляет или обновляет заголовок (`INSERT … ON CONFLICT`),
  сохраняя `builtin` стандартных строк;
- `lastError()` — причина неудачного сохранения.

Кнопка «+» в редакторе заголовков открывает `FetchHeaderDialog`: список
известных заголовков с отметками, поля «свой заголовок» (имя, значение,
описание) и кнопку «Сохранить в список». Выбранные заголовки добавляются
строками в редактор; сохранённый свой заголовок появляется в базе и в списке
для следующих запросов. Без базы диалог работает на стандартном наборе.

## 9. Типы обработчиков

`FetchApiHandlerType` сейчас содержит только `Rest`. Строковые имена —
`Format<FetchApiHandlerType>` / `From<FetchApiHandlerType>` (`rest`). Новый вид
(gRPC и т. п.) добавляется значением перечисления и веткой в
`FetchApiService::execute()`; модель, команда и документ менять не требуется.

## 10. Правило: контент не растягивает окно

Контент документа не должен растягивать или перемещать главное окно (правило
системы, см. [Документы](../documents/README.md)). Для этого:

- `DocumentArea`, `SideHostPanel` и `BottomPanel` задают своим стекам явный
  минимум `1×1`: минимум страницы (длинная строка, широкий редактор) больше не
  доходит до `QMainWindow`; не поместившийся контент обрезается;
- в FetchApi адресная строка не запрашивает ширину по тексту
  (`QSizePolicy::Ignored` по горизонтали), а строка «Запрос:» в панели свойств
  показывает адрес в сокращённом виде (`ElideMiddle`) и полный — в подсказке.

## 11. Оформление

Стандартные глиф и цвет вкладки задаёт тема:
`assets/themes/{theme}/documents.yaml` — `Content.FetchApi.FetchApi` и
`fetch-api`. Стили контролов — `assets/themes/{theme}/stylesheets/fetch-api.qss`;
лента и значок свойств оформляются общими правилами `base.qss`. Динамическое
состояние метки статуса и индикатора — свойство `state` (`success` / `error`).

## 12. Интеграция

- `ServicesFactory` (`src/Executable/RedComplexLauncher/services.cpp`):
  `registerFactory<FetchApiService>([]{ return std::make_unique<FetchApiService>(resources); })`
  и `registerFactory<FetchApiHeadersService>(…)` (справочник заголовков из базы
  `fetch_api`);
- `WidgetsBuilder` (`src/Executable/RedComplexLauncher/widgets_builder.cpp`) регистрирует
  `Content.FetchApi.FetchApi` / `fetch-api` и метаданные документа;
- команда регистрируется в `ApplicationController::initContext()`
  как `FetchApiCommand`;
- цель сборки — `RedComplexFetchApiModule`, тест — `TestFetchApi`.
- Модуль линкует `RedComplexDatabaseModule` (справочник заголовков) и
  `RedComplexBaseWidgets` (text-editor, панель свойств, лента).

## 13. Тесты

`TestFetchApi` (`tests/test_fetch_api.cpp`) проверяет разбор пар, преобразования
методов/политик/обработчиков, сборку запроса (включая тайм-ауты), запись
результата в контекст (включая `response-url` и декодирование по `charset`),
валидацию сервиса, реальный HTTP-обмен с локальным сервером, отмену запроса по
`requestId` на сервисе и в документе (кнопка ленты, `BackgroundTaskRegistry`,
отсутствие утечки задач и `requestFailed` при отмене), живое применение общего
размера шрифта к редакторам, а также редактор: параметры, их текстовый вид
(`имя: значение`, `array[0].field`), кодировку и
text-editor ответа, стабильность `location`, диалог известных заголовков и
справочник заголовков на реальной миграции временной базы `fetch_api`.

## 14. См. также

- [Контексты](../contexts/README.md)
- [Документы](../documents/README.md)
- [Типы баз данных](../database-types/README.md)
- [Команды консоли](../console/commands.md)
- [SystemRouter](../system-router/README.md)
