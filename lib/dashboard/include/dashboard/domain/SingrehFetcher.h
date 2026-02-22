#pragma once

#include <Arduino.h>

#include "dashboard/core/DataStore.h"
#include "dashboard/services/HttpClient.h"

namespace dashboard::domain {

class SingrehFetcher {
 public:
  SingrehFetcher(dashboard::services::HttpClient &http, dashboard::DataStore &store)
      : http_(http), store_(store) {}

  void setPreferredIndex(int idx);
  void nextStation();
  int preferredIndex() const { return preferredIndex_; }

  // strictSelect:
  // - true: sempre tenta apenas a estação preferida e retorna true mesmo sem dados (out.valid=false).
  // - false: varre estações GO até encontrar dados válidos.
  bool fetch(dashboard::SingrehData &out, String &errOut, bool strictSelect);

 private:
  dashboard::services::HttpClient &http_;
  dashboard::DataStore &store_;

  int preferredIndex_ = 0;

  static constexpr int kStationCount_ = 7;
  static const char *const kStationsGo_[kStationCount_];

  bool fetchStationMeta(const char *stationCode, dashboard::SingrehData &out, String &errOut);
  bool fetchSeriesForStation(const char *stationCode, dashboard::SingrehData &out, String &errOut);
};

}  // namespace dashboard::domain
