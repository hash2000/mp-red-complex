#include "Libs/Diag/metrics/otlp_encoder.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QVariantMap>

namespace {

/// Значение атрибута в OTLP: строки — единственный используемый тип.
QJsonArray attributesToJson(const QVariantMap& attributes) {
	QJsonArray result;
	for (auto it = attributes.cbegin(); it != attributes.cend(); it++) {
		result.append(QJsonObject{
			{ QStringLiteral("key"), it.key() },
			{ QStringLiteral("value"), QJsonObject{ { QStringLiteral("stringValue"), it.value().toString() } } },
		});
	}
	return result;
}

QString nanoseconds(qint64 milliseconds) {
	return QString::number(milliseconds * 1000000);
}

/// Одна метрика в снимке: точки с общим именем и типом.
struct MetricGroup {
	QString name;
	QString unit;
	QString description;
	bool gauge = false;
	QJsonArray dataPoints;
};

QString groupKey(const MetricPoint& point) {
	return point.name + QLatin1Char('\x1f') + (point.isGauge ? QStringLiteral("g") : QStringLiteral("s"))
		+ QLatin1Char('\x1f') + point.unit + QLatin1Char('\x1f') + point.description;
}

QJsonObject pointToJson(const MetricPoint& point) {
	QJsonObject result;
	result.insert(QStringLiteral("attributes"), attributesToJson(point.attributes));
	result.insert(QStringLiteral("startTimeUnixNano"), nanoseconds(point.startMs));
	result.insert(QStringLiteral("timeUnixNano"), nanoseconds(point.timeMs));

	if (point.isGauge) {
		result.insert(QStringLiteral("asDouble"), point.doubleValue);
	}
	else {
		// int64 в OTLP/JSON кодируется строкой.
		result.insert(QStringLiteral("asInt"), QString::number(point.intValue));
	}

	return result;
}

} // namespace

QByteArray OtlpMetricEncoder::encode(const MetricSnapshot& snapshot,
	const OtlpResource& resource) {
	QVariantMap resourceAttributes;
	resourceAttributes.insert(QStringLiteral("service.name"), resource.serviceName);
	resourceAttributes.insert(QStringLiteral("service.instance.id"), resource.serviceInstanceId);
	resourceAttributes.insert(QStringLiteral("telemetry.sdk.name"), resource.sdkName);
	resourceAttributes.insert(QStringLiteral("telemetry.sdk.language"), QStringLiteral("cpp"));
	resourceAttributes.insert(QStringLiteral("telemetry.sdk.version"), resource.sdkVersion);

	if (!resource.serviceVersion.isEmpty()) {
		resourceAttributes.insert(QStringLiteral("service.version"), resource.serviceVersion);
	}
	if (!resource.hostName.isEmpty()) {
		resourceAttributes.insert(QStringLiteral("host.name"), resource.hostName);
	}

	QMap<QString, MetricGroup> groups;
	for (const auto& point : snapshot.points) {
		const auto key = groupKey(point);
		auto it = groups.find(key);
		if (it == groups.end()) {
			MetricGroup group;
			group.name = point.name;
			group.unit = point.unit;
			group.description = point.description;
			group.gauge = point.isGauge;
			it = groups.insert(key, group);
		}
		it->dataPoints.append(pointToJson(point));
	}

	QJsonArray metrics;
	for (const auto& group : groups) {
		QJsonObject metric{
			{ QStringLiteral("name"), group.name },
		};

		if (!group.unit.isEmpty()) {
			metric.insert(QStringLiteral("unit"), group.unit);
		}
		if (!group.description.isEmpty()) {
			metric.insert(QStringLiteral("description"), group.description);
		}

		if (group.gauge) {
			metric.insert(QStringLiteral("gauge"),
				QJsonObject{ { QStringLiteral("dataPoints"), group.dataPoints } });
		}
		else {
			metric.insert(QStringLiteral("sum"), QJsonObject{
				{ QStringLiteral("aggregationTemporality"), 2 }, // cumulative
				{ QStringLiteral("isMonotonic"), true },
				{ QStringLiteral("dataPoints"), group.dataPoints },
			});
		}

		metrics.append(metric);
	}

	const QJsonObject scope{
		{ QStringLiteral("name"), resource.sdkName },
		{ QStringLiteral("version"), resource.sdkVersion },
	};

	const QJsonObject scopeMetrics{
		{ QStringLiteral("scope"), scope },
		{ QStringLiteral("metrics"), metrics },
	};

	const QJsonObject resourceMetrics{
		{ QStringLiteral("resource"),
			QJsonObject{ { QStringLiteral("attributes"), attributesToJson(resourceAttributes) } } },
		{ QStringLiteral("scopeMetrics"), QJsonArray{ scopeMetrics } },
	};

	const QJsonObject root{
		{ QStringLiteral("resourceMetrics"), QJsonArray{ resourceMetrics } },
	};

	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
