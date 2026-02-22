#pragma once

#include <Arduino.h>

#include "dashboard/core/ConfigStore.h"
#include "dashboard/core/DataStore.h"
#include "dashboard/services/HttpClient.h"

namespace dashboard::domain {

class AstroFetcher {
 public:
  AstroFetcher(dashboard::services::HttpClient &http, dashboard::DataStore &store)
      : http_(http), store_(store) {}

  bool fetch(const dashboard::AppConfig &cfg, dashboard::AstroData &out, String &errOut);

 private:
  dashboard::services::HttpClient &http_;
  dashboard::DataStore &store_;
};

}  // namespace dashboard::domain

