# Метрики и OTLP

`Libs/Diag` собирает метрики процесса и отправляет их по **OTLP/HTTP** (JSON) в
коллектор OpenTelemetry; дальше их забирает Prometheus. Экспорт живёт в
отдельном потоке, поэтому зависший интерфейс не останавливает выгрузку.

## Включение

Метрики работают из коробки, если коллектор запущен на этой машине:

```powershell
# По умолчанию: http://127.0.0.1:4318, период 15 с
.\build\x64-Clang-Debug\RedComplexLauncher.exe
```

| Переменная | По умолчанию | Назначение |
|------------|--------------|------------|
| `REDCOMPLEX_OTLP_ENDPOINT` | `http://127.0.0.1:4318` | Базовый адрес OTLP/HTTP. `off` (или `none`/`disabled`) выключает экспорт. |
| `REDCOMPLEX_OTLP_INTERVAL_SECONDS` | `15` | Период отправки, 1–3600 с. |
| `REDCOMPLEX_OTLP_TOKEN` | не задан | Уходит заголовком `Authorization: Bearer`. |

Адрес может содержать путь (`http://host:4318/otlp`); `/v1/metrics`
дописывается автоматически.

Проверить состояние можно командой `diag status` и в диалоге «Инфо»: там видны
приёмник, период, число отправленных батчей и точек, ошибки.

## Что отправляется

Ресурс: `service.name`, `service.version`, `service.instance.id`, `host.name`,
`telemetry.sdk.{name,language,version}`. Счётчики монотонны и накапливаются с
момента создания серии, измерения отдают текущее значение.

| Метрика | Тип | Единица | Атрибуты | Смысл |
|---------|-----|---------|----------|-------|
| `redcomplex.log.records` | счётчик | `1` | `level` | записи журнала по уровням |
| `redcomplex.log.breadcrumbs` | счётчик | `1` | — | добавленные breadcrumbs |
| `redcomplex.crash.reports` | счётчик | `1` | `kind` | отчёты о падениях (`unhandled-exception`, `fast-fail`, `stack-overflow`, `hang`, `terminated`) |
| `redcomplex.crash.wer_imported` | счётчик | `1` | — | импортированные дампы WER |
| `redcomplex.uploader.batches` | счётчик | `1` | `result` (`ok`/`failed`) | отправки отчётов на приёмник |
| `redcomplex.bundle.created` | счётчик | `1` | — | собранные диагностические архивы |
| `redcomplex.process.uptime` | измерение | `s` | — | время работы процесса |
| `redcomplex.process.memory.rss` | измерение | `By` | — | резидентная память |

### Метрики Collab (`redcomplex.collab.*`)

Модуль Collab пишет метрики через `MetricsService::active()` (теми же счётчиками
и измерениями, поэтому они попадают и в OTLP-экспорт при активном `MetricsService`,
и в снимок `collab-diagnostics format=json`): gauges `services`, `peers`,
`locks.held`, `policy.revision`, `fanout.relays`, `failover.duration_ms`,
`nat.mapped`, `nat.cgnat`, `net.relayed`; counters `denied`, `failover.count`,
`failover.duration_sum` (мс), `presence.messages`, `presence.dropped`,
`fanout.copies`, `nat.mappings`, `nat.failures`. Полный состав, тип каждой метрики
и смысл длительности failover описаны в разделе 15 плана
[серверов и сервисов](../collab-servers/README.md) (без дублирования таблицы здесь).
В архив диагностики сводка без секретов добавляется сторонними сервисами через
`DiagnosticsService::registerBundleContributor` — Collab пишет секцию `extra.collab`
в `manifest.json` (регистрация в `ServicesFactory` через `QPointer` на созданный
`CollabHostService`).

## Коллектор

Минимальный конфигурационный файл локального коллектора (`otelcol`):

```yaml
receivers:
  otlp:
    protocols:
      http:
        endpoint: 127.0.0.1:4318
      grpc:
        endpoint: 127.0.0.1:4317

exporters:
  # Вариант 1: отдать метрики Prometheus, который их заберёт.
  prometheus:
    endpoint: 0.0.0.0:9464
  # Вариант 2: смотреть, что приходит, в журнале коллектора.
  debug:
    verbosity: detailed

service:
  pipelines:
    metrics:
      receivers: [otlp]
      exporters: [prometheus]
```

Конфигурация уже установленного коллектора лежит в
`C:\Program Files\OpenTelemetry Collector\config.yaml`; после правки службу
нужно перезапустить:

```powershell
Restart-Service otelcol
```

Prometheus забирает метрики с коллектора:

```yaml
scrape_configs:
  - job_name: redcomplex
    scrape_interval: 15s
    static_configs:
      - targets: ['collector-host:9464']
```

Экспортёр OTLP добавляет к именам суффикс единицы и `_total` для счётчиков
(настраивается в коллекторе), поэтому в Prometheus имена выглядят так:

```promql
# Записи журнала по уровням
sum by (level) (rate(redcomplex_log_records_total[5m]))

# Падения по типам
sum by (kind) (increase(redcomplex_crash_reports_total[1h]))

# Память процесса
redcomplex_process_memory_rss_bytes

# Отправки отчётов
sum by (result) (rate(redcomplex_uploader_batches_total[5m]))
```

## Проверка без Prometheus

Коллектор отдаёт собственную телеметрию в формате Prometheus на порту `8888`.
Счётчик принятых точек растёт при каждом нашем экспорте:

```powershell
(Invoke-WebRequest 'http://127.0.0.1:8888/metrics').Content -split "`n" |
    Select-String 'otelcol_receiver_accepted_metric_points\{receiver="otlp"'
```

Если число не растёт, проверьте: коллектор запущен, порт 4318 слушается,
`REDCOMPLEX_OTLP_ENDPOINT` верен, а в журнале приложения нет
`Metrics export failed`.

## Ограничения

- Счётчики живут в процессе: после перезапуска начинаются заново.
- Последний интервал перед падением может потеряться: метрики отправляются раз
  в 15 секунд, а аварийный обработчик их не выгружает.
- Приёмник должен принимать OTLP/HTTP JSON (коллектор принимает; если
  используется сторонний шлюз — проверьте).
