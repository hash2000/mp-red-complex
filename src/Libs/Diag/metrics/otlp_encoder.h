#pragma once
#include "Libs/Diag/metrics/metric_types.h"

#include <QByteArray>
#include <QString>

/// Ресурс, к которому относятся метрики: приложение, версия, экземпляр.
struct OtlpResource {
	QString serviceName;
	QString serviceVersion;
	QString serviceInstanceId;
	QString hostName;
	QString sdkName = QStringLiteral("redcomplex.diag");
	QString sdkVersion = QStringLiteral("0.1.0");
};

/// Кодирует снимок метрик в OTLP/HTTP JSON (`ExportMetricsServiceRequest`).
///
/// Протокол OTLP/JSON выбран потому, что коллектор принимает его без
/// protobuf-зависимостей; формат — официальное JSON-представление protobuf.
class OtlpMetricEncoder {
public:
	static QByteArray encode(const MetricSnapshot& snapshot, const OtlpResource& resource);
};
