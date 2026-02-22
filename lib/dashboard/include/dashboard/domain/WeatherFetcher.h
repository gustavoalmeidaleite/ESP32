#pragma once

#include <Arduino.h>

#include "dashboard/core/ConfigStore.h"
#include "dashboard/core/DataStore.h"
#include "dashboard/services/HttpClient.h"

namespace dashboard::domain {

class WeatherFetcher {
 public:
  WeatherFetcher(dashboard::services::HttpClient &http, dashboard::DataStore &store)
      : http_(http), store_(store) {}

  bool fetchOpenMeteo(const dashboard::AppConfig &cfg, dashboard::WeatherData &out, String &errOut);
  bool fetchWttr(const dashboard::AppConfig &cfg, dashboard::WeatherData &out, String &errOut);
  bool fetchMoonWttr(const dashboard::AppConfig &cfg, char outPhase[16], int &outIllumPct,
                     String &errOut);

 private:
  dashboard::services::HttpClient &http_;
  dashboard::DataStore &store_;

  bool fetchWttrPayload(const dashboard::AppConfig &cfg, String &payload, String &errOut);
  static const char *weatherCodePt(int code);
};

}  // namespace dashboard::domain

