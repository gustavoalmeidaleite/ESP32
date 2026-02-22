#pragma once

#include <Arduino.h>

#include "dashboard/core/Types.h"

namespace dashboard {

class DataStore {
 public:
  DataStore();

  MarketData market() const;
  WeatherData weather() const;
  SingrehData singreh() const;
  AstroData astro() const;
  SystemMetrics system() const;
  ApiMetric apiMetric(ApiEndpointId id) const;

  void setMarket(const MarketData &v);
  void setWeather(const WeatherData &v);
  void setSingreh(const SingrehData &v);
  void setAstro(const AstroData &v);
  void setSystem(const SystemMetrics &v);

  void setSeries(ChartAsset a, const float *values, int count);
  int seriesCount(ChartAsset a) const;
  void copySeries(ChartAsset a, float *outValues, int maxCount, int &outCount) const;

  void setReservatorios(const ReservatorioItem *items, int count, uint32_t lastOkMs,
                        const char *errMsg);
  void setReservatoriosError(const char *errMsg);
  void getReservatorios(ReservatorioItem *outItems, int &outCount, uint32_t &outLastOkMs,
                        String &outErr) const;

  void recordFailure(FailureSource src, const String &detail);
  void clearFailure();
  FailureSource lastFailureSource() const;
  String lastFailureDetail() const;
  uint32_t lastFailureMs() const;
  uint32_t lastAnyApiOkMs() const;

  void recordApiResult(ApiEndpointId id, int httpCode, uint32_t latencyMs, bool ok,
                       const String &errMsg);

 private:
  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;

  MarketData market_ = {NAN, NAN, NAN, NAN, NAN, NAN, NAN, 0};
  WeatherData weather_ = {};
  SingrehData singreh_ = {};
  AstroData astro_ = {};
  SystemMetrics system_ = {};

  float series_[CHART_COUNT][24] = {};
  int seriesCount_[CHART_COUNT] = {};

  ReservatorioItem reserv_[8] = {};
  int reservCount_ = 0;
  uint32_t reservLastOkMs_ = 0;
  char reservLastErr_[96] = "";

  ApiMetric apiMetrics_[API_COUNT] = {};

  FailureSource lastFailureSource_ = FAIL_NONE;
  char lastFailureDetail_[80] = "";
  uint32_t lastFailureMs_ = 0;
  uint32_t lastAnyApiOkMs_ = 0;
};

}  // namespace dashboard
