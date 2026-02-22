#pragma once

#include <Arduino.h>

#include "dashboard/core/Commands.h"
#include "dashboard/core/ConfigStore.h"
#include "dashboard/core/DataStore.h"
#include "dashboard/domain/AstroFetcher.h"
#include "dashboard/domain/MarketFetcher.h"
#include "dashboard/domain/ReservatoriosFetcher.h"
#include "dashboard/domain/SingrehFetcher.h"
#include "dashboard/domain/WeatherFetcher.h"
#include "dashboard/services/HttpClient.h"
#include "dashboard/services/PortalService.h"
#include "dashboard/services/SystemService.h"
#include "dashboard/services/WifiService.h"
#include "dashboard/ui/UiController.h"

namespace dashboard {

class App {
 public:
  void begin();

 private:
  static void uiTaskTrampoline(void *param);
  static void dataTaskTrampoline(void *param);

  void uiTask();
  void dataTask();

  dashboard::ConfigStore config_;
  dashboard::DataStore store_;
  dashboard::services::WifiService wifi_;
  dashboard::services::PortalService portal_{config_};
  dashboard::services::SystemService system_;
  dashboard::services::HttpClient http_{store_};

  dashboard::domain::MarketFetcher market_{http_, store_};
  dashboard::domain::WeatherFetcher weather_{http_, store_};
  dashboard::domain::AstroFetcher astro_{http_, store_};
  dashboard::domain::SingrehFetcher singreh_{http_, store_};
  dashboard::domain::ReservatoriosFetcher reserv_{store_};

  QueueHandle_t commandQueue_ = nullptr;
  dashboard::ui::UiController ui_{config_, store_, portal_, nullptr};

  TaskHandle_t uiTaskHandle_ = nullptr;
  TaskHandle_t dataTaskHandle_ = nullptr;
};

}  // namespace dashboard
