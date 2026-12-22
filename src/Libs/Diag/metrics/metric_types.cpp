#include "Libs/Diag/metrics/metric_types.h"
#include "Libs/Diag/metrics/metric_series.h"

MetricCounter::MetricCounter(std::shared_ptr<MetricSeries> series)
	: series(std::move(series)) {
}

void MetricCounter::add(qint64 delta) {
	if (series) {
		series->intValue.fetch_add(delta, std::memory_order_relaxed);
	}
}

qint64 MetricCounter::value() const {
	return series ? series->intValue.load(std::memory_order_relaxed) : 0;
}

bool MetricCounter::isValid() const {
	return series != nullptr;
}

MetricGauge::MetricGauge(std::shared_ptr<MetricSeries> series)
	: series(std::move(series)) {
}

void MetricGauge::set(double value) {
	if (series) {
		series->doubleValue.store(value, std::memory_order_relaxed);
	}
}

double MetricGauge::value() const {
	return series ? series->doubleValue.load(std::memory_order_relaxed) : 0.0;
}

bool MetricGauge::isValid() const {
	return series != nullptr;
}
