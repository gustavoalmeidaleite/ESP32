#pragma once

#include <Arduino.h>

#include "dashboard/core/DataStore.h"
#include "dashboard/services/HttpClient.h"

namespace dashboard::domain {

class MarketFetcher {
 public:
  MarketFetcher(dashboard::services::HttpClient &http, dashboard::DataStore &store)
      : http_(http), store_(store) {}

  bool fetchCurrent();
  void refresh24hSeries();

 private:
  dashboard::services::HttpClient &http_;
  dashboard::DataStore &store_;

  static bool parseSparkSeries(const String &payload, const char *symbol, float *outArr, int &outCount);
  bool fetchYahooSpark(const String &symbols, const String &range, const String &interval, String &payload,
                       String &errOut);
  bool fetchFxAndBtc(float &outUsdBrl, float &outBtcUsd, String &errOut);
  bool fetchIndices(float &outIbov, float &outSp500, float &outVix, float &outGold, String &errOut);
  bool fetchBtc24hSeries(const char *symbol, float *outArr, int &outCount, String &errOut);
};

}  // namespace dashboard::domain

