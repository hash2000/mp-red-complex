# Libs/Diag — журнал и диагностика

Инфраструктурная библиотека без зависимостей от GUI, `Engine` и модулей:
подключается и к `Launcher`, и к консольному серверу, и к игровому клиенту.
Зависимости — `Qt6::Core` и `ZLIB` (для ZIP-архива отчёта).

## Что внутри

```
log/log_level.*              уровни журнала и преобразование QtMsgType
log/log_record.*             запись журнала и её JSON-представление
log/i_log_sink.h             интерфейс приёмника записей
log/log_ring_buffer_sink.*   последние записи в памяти (кольцевой буфер)
log/log_rotating_file_sink.* файл с ротацией: <base>.log, <base>.1.log, ...
log/log_redactor.*           обезличивание: домашние пути, почта, секреты
log/log_service.*            установка обработчика Qt, уровни, flush, breadcrumbs
breadcrumbs/*                последние действия приложения
bundle/environment_snapshot.* снимок окружения для манифеста
bundle/diagnostics_zip_writer.* минимальный писатель ZIP (store/deflate)
bundle/diagnostics_bundle.*  сборка архива: manifest.json + логи + breadcrumbs
```

## Подключение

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

## Правила

- Обработчик сообщений Qt глобальный: одновременно работает один `LogService`,
  повторный `start()` возвращает `false`.
- Записи обезличиваются до попадания в буфер и файл: домашние каталоги,
  почтовые адреса, значения `token=`, `password=`, `Authorization: Bearer`.
  Содержимое документов в журнал писать нельзя — правила этого не покрывают.
- IP-адреса не скрываются: они нужны для разбора сетевых проблем.
- Длинные записи обрезаются до 32 КБ.
- Файл журнала сбрасывается на диск после каждой записи: хвост должен пережить
  падение процесса. Это осознанный обмен скорости на надёжность; при массовом
  `qDebug` в отладочной сборке файловый приёмник лучше отключать.
- Записи, накопленные в кольцевом буфере до подключения файла (ранний старт),
  дописываются в файл при `enableFileLogging()`: начало журнала не теряется.

## Диагностический архив

```cpp
DiagnosticsBundleRequest request;
request.archivePath = QStringLiteral("diagnostics.zip");
request.extraManifest.insert(QStringLiteral("profile"), profileName);
DiagnosticsBundle::write(request, *log, &error);
```

Внутри: `manifest.json` (окружение, версия, время сессии, состав журнала),
`logs/records.jsonl` (последние записи), `logs/<имя>.log` (текущий файл),
`breadcrumbs.json`. Архив можно отправить вручную — сервер не нужен.

## Дальше

- `Content/DiagnosticsModule`: команды `diag status/logs/bundle/send` и
  документ «Диагностика».
- Краш-репорты (Фаза 2): Crashpad + символы в CI, watchdog зависаний.
- Метрики (Фаза 3): OTLP-экспорт через `otel-collector`, Prometheus на серверах.
