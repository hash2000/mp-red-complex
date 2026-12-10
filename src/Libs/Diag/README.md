# Libs/Diag — журнал и диагностика

Инфраструктурная библиотека без зависимостей от GUI, `Engine` и модулей:
подключается и к `Launcher`, и к консольному серверу, и к игровому клиенту.
Зависимости — `Qt6::Core`, `Qt6::Network` и `ZLIB` (ZIP-архив отчёта);
на Windows дополнительно `dbghelp` (minidump).

## Что внутри

```
log/log_level.*              уровни журнала и преобразование QtMsgType
log/log_record.*             запись журнала и её JSON-представление
log/i_log_sink.h             интерфейс приёмника записей
log/log_ring_buffer_sink.*   последние записи в памяти (кольцевой буфер)
log/log_rotating_file_sink.* файл с ротацией: <base>.log, <base>.1.log, ...
log/log_redactor.*           обезличивание: домашние пути, почта, секреты
log/log_service.*            установка обработчика Qt, уровни, flush, breadcrumbs
breadcrumbs/*                последние действия приложения + журнал на диске
bundle/environment_snapshot.* снимок окружения для манифеста
bundle/diagnostics_zip_writer.* минимальный писатель ZIP (store/deflate)
bundle/diagnostics_bundle.*  сборка архива: manifest + логи + breadcrumbs + дампы
crash/crash_report.*         отчёт: пара json+dmp, сканирование, ротация
crash/crash_reporter.*       обработчики исключений, minidump, watchdog зависаний
crash/crash_uploader.*       догрузка отчётов на приёмник (офлайн-очередь)
```

## Журнал

```cpp
auto log = std::make_unique<LogService>();
LogServiceOptions options;
options.minimumLevel = LogLevel::Info;
options.ringCapacity = 4096;
options.redact = true;
log->start(options);

// Файловый приёмник включается, когда известен каталог профиля.
LogFileOptions fileOptions;
fileOptions.directory = profileDir->absoluteFilePath(QStringLiteral("logs"));
fileOptions.baseName = QStringLiteral("launcher");
log->enableFileLogging(fileOptions);

log->addBreadcrumb("app", "viewport created");
```

После `start()` обычные `qDebug/qInfo/qWarning/qCritical/qFatal` попадают в
журнал; предыдущий обработчик Qt сохраняется и получает сообщения дальше,
поэтому вывод в консоль не пропадает.

## Отчёты о падениях

```cpp
CrashReporterOptions options;
options.directory = profileDir->absoluteFilePath(QStringLiteral("crashes"));
options.applicationName = "red-complex";
options.hangTimeoutSeconds = 20;

CrashReporter reporter;
reporter.install(options);
reporter.setBreadcrumbsJournal(&log->breadcrumbs(),
    profileDir->absoluteFilePath(QStringLiteral("crashes/breadcrumbs.jsonl")));

if (const auto previous = reporter.previousSessionReport()) {
    qCritical() << "Прошлая сессия завершилась аварийно:" << previous->summary
                << previous->dumpPath;
}
```

Что перехватывается:

- необработанное исключение (`SetUnhandledExceptionFilter`) — основной путь;
- `std::terminate` и обращение к чисто виртуальной функции;
- зависание интерфейса: watchdog-поток снимает дамп всех потоков, если
  heartbeat из GUI-потока не менялся дольше `hangTimeoutSeconds`;
- `captureDump(kind, summary)` — снимок по требованию (кнопка «Диагностика»,
  тесты).

Как устроено и почему так:

- Дамп пишется **внутри процесса** (`MiniDumpWriteDump`): только там доступен
  `EXCEPTION_POINTERS`, а с ним в дампе появляются код исключения, адрес и
  модуль. Отчёт-обработчик при этом пишет только Win32-вызовами, без Qt и
  выделения памяти, чтобы пережить повреждённое состояние.
- Дампы по умолчанию небольшие (`MiniDumpNormal` + thread info + unloaded
  modules), `fullMemory` включает полную память.
- Отчёты ротируются: хранится `maxReports` последних пар json+dmp.
- В JSON-отчёте `exceptionCode` — беззнаковый код (`0xC0000005` = `3221225477`),
  по нему удобно проверять пайплайн в CI.
- Breadcrumbs дублируются в `crashes/breadcrumbs.jsonl`, поэтому события до
  падения не теряются и попадают в архив.
- **Ограничение:** fast-fail (`abort()`, переполнение стека, повреждение кучи)
  обходит `SetUnhandledExceptionFilter` и дампа не даст. Для этих случаев
  нужен out-of-process обработчик с регистрацией в WER — следующий шаг.

### Отправка на приёмник

Отчёты копятся на диске и отправляются при следующих запусках, поэтому
работает и офлайн:

```bash
set REDCOMPLEX_DIAG_UPLOAD_URL=https://diag.example.com/api/crash
set REDCOMPLEX_DIAG_UPLOAD_TOKEN=<необязательный токен>
```

`CrashReportUploader` шлёт `multipart/form-data` с полями `report` (JSON) и
`dump` (minidump), повторяет попытки и переносит отправленное в `uploaded/`.
Приёмник — любой HTTP-сервис, принимающий multipart; при пустом адресе
отправка выключена и всё остаётся локально.

### Символизация

Release собирается с `/Z7` и линкуется с `/DEBUG`: рядом с бинарником лежит
`.pdb`. Разбор дампа:

```bat
cdb -z crashes\report-...dmp -y <каталог с .pdb> -c "!analyze -v; q"
```

Без `.pdb` от той же сборки дамп содержит только адреса. В CI `.pdb` нужно
складывать в символьный сервер или артефакт релиза.

## Диагностический архив

```cpp
DiagnosticsBundleRequest request;
request.archivePath = QStringLiteral("diagnostics.zip");
request.crashDirectory = crashesDir;
request.extraManifest.insert(QStringLiteral("profile"), profileName);
DiagnosticsBundle::write(request, *log, &error);
```

Внутри: `manifest.json` (окружение, версия, время сессии, состав журнала,
сводка отчётов), `logs/records.jsonl`, `logs/<имя>.log`, `breadcrumbs.json`,
`crashes/<имя>.json`, `crashes/<имя>.dmp`, `crashes/breadcrumbs.jsonl`.

## Правила

- Обработчик сообщений Qt глобальный: одновременно работает один `LogService`,
  повторный `start()` возвращает `false`.
- Записи обезличиваются до попадания в буфер и файл: домашние каталоги,
  почтовые адреса, значения `token=`, `password=`, `Authorization: Bearer`.
  Содержимое документов в журнал писать нельзя — правила этого не покрывают.
- IP-адреса не скрываются: они нужны для разбора сетевых проблем.
- Длинные записи обрезаются до 32 КБ.
- Файл журнала сбрасывается на диск после каждой записи: хвост должен пережить
  падение процесса.
- Записи, накопленные в кольцевом буфере до подключения файла (ранний старт),
  дописываются в файл при `enableFileLogging()`.

## Дальше

- `Content/DiagnosticsModule` (`diag`-команда и документ «Диагностика») уже
  использует библиотеку через `LogService::active()`, `CrashReporter::active()`
  и `CrashReportUploader::active()`.
- Out-of-process обработчик + WER для fast-fail и переполнения стека.
- Метрики (OTLP → `otel-collector` → Prometheus) на серверах.
