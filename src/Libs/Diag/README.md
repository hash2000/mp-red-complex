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
crash/crash_reporter.*       установка обработчиков, дамп, watchdog, WER-импорт
crash/crash_uploader.*       догрузка отчётов на приёмник (офлайн-очередь)
crash/wer_support.*          настройки WER и импорт его дампов
handler/main.cpp             RedComplexCrashHandler.exe: отладочный цикл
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
reporter.setBreadcrumbsJournal(&log->breadcrumbs(),
    profileDir->absoluteFilePath(QStringLiteral("crashes/breadcrumbs.jsonl")));
reporter.install(options);

if (const auto previous = reporter.previousSessionReport()) {
    qCritical() << "Прошлая сессия завершилась аварийно:" << previous->summary
                << previous->dumpPath;
}
```

Что перехватывается:

| Сбой | Механизм |
|---|---|
| необработанное исключение SEH | внешний обработчик, второе прохождение |
| fast-fail (`abort`, `__fastfail`, `/GS`) | внешний обработчик (`0xC0000409`, `0xC0000602`) |
| переполнение стека | внешний обработчик (`0xC00000FD`) |
| `std::terminate`, purecall | fast-fail → внешний обработчик |
| зависание интерфейса | watchdog-поток внутри процесса |
| снимок по требованию | `captureDump()` внутри процесса |
| дамп WER от прошлого запуска | импорт при старте |

### Внешний обработчик

`RedComplexCrashHandler.exe` запускается приложением при старте и подключается
отладчиком к своему родителю (`DebugActiveProcess`). Отладчик получает **второе
прохождение** исключения: процесс ещё жив, поэтому `MiniDumpWriteDump` снимает
полный дамп с `ExceptionStream`, стеками потоков и списком модулей. Первые
прохождения всегда отдаются приложению (`DBG_EXCEPTION_NOT_HANDLED`), поэтому
SEH, `catch` и vectored-обработчики работают как без отладчика.

Почему отладчик, а не «дамп после завершения процесса»: после выхода процесса
`MiniDumpWriteDump` по его handle не работает (проверено), а fast-fail и
переполнение стека не доходят до `SetUnhandledExceptionFilter`. Отладочный цикл
даёт такие дампы без прав администратора.

Ограничения: если приложение уже под отладчиком (Visual Studio), обработчик не
подключится и останется внутрипроцессный SEH-фильтр; `outOfProcess = false`
отключает обработчик принудительно. Подключённый отладчик отключает WER для
этого процесса — поэтому обработчик обязан снимать дамп сам.

### WER

WER — вторая линия на случай, когда обработчик не подключился. Локальные дампы
настраиваются в HKLM и требуют прав администратора:

```powershell
# Однократно, от имени администратора
.\scripts\enable-wer-dumps.ps1
```

Скрипт создаёт `HKLM\...\LocalDumps\Launcher.exe` с `DumpFolder`, `DumpType=2`
и `DumpCount`. WER пишет дамп сам, в том числе при fast-fail и переполнении
стека. При следующем запуске `CrashReporter::install()` импортирует дампы
(`WerSupport::importDumps`) в каталог отчётов как `wer-*.dmp` с JSON того же
формата; дамп, для которого обработчик уже написал отчёт (тот же pid и время
в пределах двух минут), пропускается. `-Remove` у скрипта убирает настройку.

### Как устроено

- Дампы по умолчанию небольшие (`MiniDumpNormal` + thread info + unloaded
  modules), `fullMemory` включает полную память.
- Отчёты ротируются: хранится `maxReports` последних пар json+dmp.
- В JSON-отчёте `exceptionCode` — беззнаковый код (`0xC0000005` = `3221225477`),
  по нему удобно проверять пайплайн в CI.
- Breadcrumbs дублируются в `crashes/breadcrumbs.jsonl`, поэтому события до
  падения не теряются и попадают в архив.
- Завершение без исключения отчётом не считается: обработчик пишет отчёт
  только для аварийных кодов (≥ `0xC0000000`), чтобы закрытие приложения и
  `TerminateProcess` не засоряли каталог.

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
- Метрики (OTLP → `otel-collector` → Prometheus) на серверах.
