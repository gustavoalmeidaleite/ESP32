#pragma once

#include <Arduino.h>

#include "dashboard/core/ConfigStore.h"
#include "dashboard/core/DataStore.h"

namespace dashboard::services {

class WifiService {
 public:
  void connectIfNeeded(const dashboard::AppConfig &cfg, bool portalActive, bool wizardActive,
                       dashboard::DataStore &store);
  void ensureTimeSynced(const dashboard::AppConfig &cfg);
  void resetTimeSync();

 private:
  bool timeSynced_ = false;
  uint32_t lastTimeSyncTryMs_ = 0;
  uint32_t lastWifiTryMs_ = 0;

  static constexpr uint32_t kWifiRetryIntervalMs = 10000;
  static constexpr uint32_t kTimeSyncRetryMs = 60000;
};

}  // namespace dashboard::services

