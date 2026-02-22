#include "dashboard/core/DataStore.h"

#include <string.h>

namespace dashboard {

DataStore::DataStore() = default;

MarketData DataStore::market() const {
  MarketData snap;
  portENTER_CRITICAL(&mux_);
  snap = market_;
  portEXIT_CRITICAL(&mux_);
  return snap;
}

WeatherData DataStore::weather() const {
  WeatherData snap;
  portENTER_CRITICAL(&mux_);
  snap = weather_;
  portEXIT_CRITICAL(&mux_);
  return snap;
}

SingrehData DataStore::singreh() const {
  SingrehData snap;
  portENTER_CRITICAL(&mux_);
  snap = singreh_;
  portEXIT_CRITICAL(&mux_);
  return snap;
}

AstroData DataStore::astro() const {
  AstroData snap;
  portENTER_CRITICAL(&mux_);
  snap = astro_;
  portEXIT_CRITICAL(&mux_);
  return snap;
}

SystemMetrics DataStore::system() const {
  SystemMetrics snap;
  portENTER_CRITICAL(&mux_);
  snap = system_;
  portEXIT_CRITICAL(&mux_);
  return snap;
}

ApiMetric DataStore::apiMetric(ApiEndpointId id) const {
  ApiMetric snap = {};
  if (id < 0 || id >= API_COUNT) return snap;
  portENTER_CRITICAL(&mux_);
  snap = apiMetrics_[(int)id];
  portEXIT_CRITICAL(&mux_);
  return snap;
}

void DataStore::setMarket(const MarketData &v) {
  portENTER_CRITICAL(&mux_);
  market_ = v;
  portEXIT_CRITICAL(&mux_);
}

void DataStore::setWeather(const WeatherData &v) {
  portENTER_CRITICAL(&mux_);
  weather_ = v;
  portEXIT_CRITICAL(&mux_);
}

void DataStore::setSingreh(const SingrehData &v) {
  portENTER_CRITICAL(&mux_);
  singreh_ = v;
  portEXIT_CRITICAL(&mux_);
}

void DataStore::setAstro(const AstroData &v) {
  portENTER_CRITICAL(&mux_);
  astro_ = v;
  portEXIT_CRITICAL(&mux_);
}

void DataStore::setSystem(const SystemMetrics &v) {
  portENTER_CRITICAL(&mux_);
  system_ = v;
  portEXIT_CRITICAL(&mux_);
}

void DataStore::setSeries(ChartAsset a, const float *values, int count) {
  if (a < 0 || a >= CHART_COUNT) return;
  if (count < 0) count = 0;
  if (count > 24) count = 24;
  portENTER_CRITICAL(&mux_);
  for (int i = 0; i < count; ++i) series_[(int)a][i] = values[i];
  seriesCount_[(int)a] = count;
  portEXIT_CRITICAL(&mux_);
}

int DataStore::seriesCount(ChartAsset a) const {
  if (a < 0 || a >= CHART_COUNT) return 0;
  int n = 0;
  portENTER_CRITICAL(&mux_);
  n = seriesCount_[(int)a];
  portEXIT_CRITICAL(&mux_);
  return n;
}

void DataStore::copySeries(ChartAsset a, float *outValues, int maxCount, int &outCount) const {
  outCount = 0;
  if (!outValues || maxCount <= 0) return;
  if (a < 0 || a >= CHART_COUNT) return;

  portENTER_CRITICAL(&mux_);
  int n = seriesCount_[(int)a];
  if (n > maxCount) n = maxCount;
  for (int i = 0; i < n; ++i) outValues[i] = series_[(int)a][i];
  portEXIT_CRITICAL(&mux_);
  outCount = n;
}

void DataStore::setReservatorios(const ReservatorioItem *items, int count, uint32_t lastOkMs,
                                 const char *errMsg) {
  if (count < 0) count = 0;
  if (count > 8) count = 8;
  portENTER_CRITICAL(&mux_);
  reservCount_ = count;
  for (int i = 0; i < count; ++i) reserv_[i] = items[i];
  reservLastOkMs_ = lastOkMs;
  if (errMsg) {
    strncpy(reservLastErr_, errMsg, sizeof(reservLastErr_) - 1);
    reservLastErr_[sizeof(reservLastErr_) - 1] = '\0';
  } else {
    reservLastErr_[0] = '\0';
  }
  portEXIT_CRITICAL(&mux_);
}

void DataStore::setReservatoriosError(const char *errMsg) {
  portENTER_CRITICAL(&mux_);
  if (errMsg) {
    strncpy(reservLastErr_, errMsg, sizeof(reservLastErr_) - 1);
    reservLastErr_[sizeof(reservLastErr_) - 1] = '\0';
  } else {
    reservLastErr_[0] = '\0';
  }
  portEXIT_CRITICAL(&mux_);
}

void DataStore::getReservatorios(ReservatorioItem *outItems, int &outCount, uint32_t &outLastOkMs,
                                 String &outErr) const {
  outCount = 0;
  outLastOkMs = 0;
  outErr = "";
  if (!outItems) return;

  portENTER_CRITICAL(&mux_);
  outCount = reservCount_;
  if (outCount > 8) outCount = 8;
  for (int i = 0; i < outCount; ++i) outItems[i] = reserv_[i];
  outLastOkMs = reservLastOkMs_;
  outErr = String(reservLastErr_);
  portEXIT_CRITICAL(&mux_);
}

void DataStore::recordFailure(FailureSource src, const String &detail) {
  portENTER_CRITICAL(&mux_);
  lastFailureSource_ = src;
  lastFailureMs_ = millis();
  strncpy(lastFailureDetail_, detail.c_str(), sizeof(lastFailureDetail_) - 1);
  lastFailureDetail_[sizeof(lastFailureDetail_) - 1] = '\0';
  portEXIT_CRITICAL(&mux_);
}

void DataStore::clearFailure() {
  portENTER_CRITICAL(&mux_);
  lastFailureSource_ = FAIL_NONE;
  lastFailureDetail_[0] = '\0';
  lastFailureMs_ = 0;
  portEXIT_CRITICAL(&mux_);
}

FailureSource DataStore::lastFailureSource() const {
  FailureSource s;
  portENTER_CRITICAL(&mux_);
  s = lastFailureSource_;
  portEXIT_CRITICAL(&mux_);
  return s;
}

String DataStore::lastFailureDetail() const {
  char buf[80];
  portENTER_CRITICAL(&mux_);
  strncpy(buf, lastFailureDetail_, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  portEXIT_CRITICAL(&mux_);
  return String(buf);
}

uint32_t DataStore::lastFailureMs() const {
  uint32_t v = 0;
  portENTER_CRITICAL(&mux_);
  v = lastFailureMs_;
  portEXIT_CRITICAL(&mux_);
  return v;
}

uint32_t DataStore::lastAnyApiOkMs() const {
  uint32_t v = 0;
  portENTER_CRITICAL(&mux_);
  v = lastAnyApiOkMs_;
  portEXIT_CRITICAL(&mux_);
  return v;
}

void DataStore::recordApiResult(ApiEndpointId id, int httpCode, uint32_t latencyMs, bool ok,
                                const String &errMsg) {
  if (id < 0 || id >= API_COUNT) id = API_OTHER;
  portENTER_CRITICAL(&mux_);
  ApiMetric &m = apiMetrics_[(int)id];
  m.lastLatencyMs = latencyMs;
  m.lastHttpCode = httpCode;
  if (ok) {
    m.lastOkMs = millis();
    lastAnyApiOkMs_ = m.lastOkMs;
    m.okCount++;
    m.lastErrMsg[0] = '\0';
  } else {
    m.lastErrMs = millis();
    m.failCount++;
    strncpy(m.lastErrMsg, errMsg.c_str(), sizeof(m.lastErrMsg) - 1);
    m.lastErrMsg[sizeof(m.lastErrMsg) - 1] = '\0';
  }
  portEXIT_CRITICAL(&mux_);
}

}  // namespace dashboard
