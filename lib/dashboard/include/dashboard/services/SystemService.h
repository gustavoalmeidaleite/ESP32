#pragma once

#include <Arduino.h>

#include "dashboard/core/DataStore.h"

namespace dashboard::services {

class SystemService {
 public:
  void begin(dashboard::DataStore &store);
  void collect(dashboard::DataStore &store);

 private:
  uint32_t bootCount_ = 0;
  char resetReason_[24] = "";

  static const char *resetReasonName(esp_reset_reason_t r);
  static void updateWifiMetrics(dashboard::SystemMetrics &s);
};

}  // namespace dashboard::services

