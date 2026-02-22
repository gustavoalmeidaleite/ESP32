#include "dashboard/App.h"

#include <WiFi.h>

#include "dashboard/core/Log.h"
#include "dashboard/core/Pins.h"

namespace dashboard {

void App::begin() {
  vTaskDelay(pdMS_TO_TICKS(120));

  pinMode(dashboard::pins::TFT_BL_PIN, OUTPUT);
  digitalWrite(dashboard::pins::TFT_BL_PIN, HIGH);

  pinMode(dashboard::pins::TOUCH_CS_PIN, OUTPUT);
  digitalWrite(dashboard::pins::TOUCH_CS_PIN, HIGH);
  pinMode(dashboard::pins::SD_CS_PIN, OUTPUT);
  digitalWrite(dashboard::pins::SD_CS_PIN, HIGH);

  config_.load();
  if (config_.consumeEraseWifiFlag()) {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, true);
  }

  commandQueue_ = xQueueCreate(8, sizeof(dashboard::AppCommand));
  ui_.setCommandQueue(commandQueue_);

  xTaskCreatePinnedToCore(uiTaskTrampoline, "uiTask", 8192, this, 1, &uiTaskHandle_, 1);
  xTaskCreatePinnedToCore(dataTaskTrampoline, "dataTask", 8192, this, 1, &dataTaskHandle_, 0);
}

void App::uiTaskTrampoline(void *param) {
  auto *self = static_cast<App *>(param);
  self->uiTask();
}

void App::dataTaskTrampoline(void *param) {
  auto *self = static_cast<App *>(param);
  self->dataTask();
}

void App::uiTask() {
  ui_.begin();

  for (;;) {
    portal_.loop();

    uint32_t pr = portal_.pendingRestartAtMs();
    if (pr && millis() > pr) {
      portal_.clearPendingRestart();
      vTaskDelay(pdMS_TO_TICKS(30));
      ESP.restart();
    }

    ui_.loop();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void App::dataTask() {
  system_.begin(store_);

  uint32_t lastFetch = millis() - 10000;
  uint32_t lastHist = millis() - 300000;
  uint32_t lastWeather = millis() - 900000;
  uint32_t lastSingreh = millis() - 600000;
  uint32_t lastAstro = millis() - 21600000;
  uint32_t lastReserv = millis() - 1800000;
  uint32_t lastSys = 0;

  uint32_t weatherBackoffMs = 3000;
  uint32_t singrehBackoffMs = 5000;
  uint32_t astroBackoffMs = 4000;
  uint32_t reservBackoffMs = 8000;

  bool singrehForceRefresh = false;
  bool singrehStrictSelect = false;

  for (;;) {
    uint32_t now = millis();

    dashboard::AppCommand cmd;
    while (commandQueue_ && xQueueReceive(commandQueue_, &cmd, 0) == pdTRUE) {
      switch (cmd.type) {
        case dashboard::CommandType::WifiConfigChanged:
          wifi_.resetTimeSync();
          break;
        case dashboard::CommandType::SingrehNextStation: {
          singreh_.nextStation();
          singrehForceRefresh = true;
          singrehStrictSelect = true;
          dashboard::SingrehData s = store_.singreh();
          strncpy(s.lastError, "SINGREH: atualizando estacao...", sizeof(s.lastError) - 1);
          s.lastError[sizeof(s.lastError) - 1] = '\0';
          store_.setSingreh(s);
          break;
        }
        case dashboard::CommandType::SingrehForceRefresh:
          singrehForceRefresh = true;
          break;
        default:
          break;
      }
    }

    dashboard::AppConfig cfg = config_.get();
    wifi_.connectIfNeeded(cfg, portal_.active(), ui_.wifiWizardActive(), store_);
    wifi_.ensureTimeSynced(cfg);

    if (now - lastFetch >= 10000) {
      market_.fetchCurrent();
      lastFetch = now;
    }

    if (now - lastSys >= 10000) {
      system_.collect(store_);
      lastSys = now;
    }

    if (now - lastHist >= 300000) {
      market_.refresh24hSeries();
      lastHist = now;
    }

    if (now - lastWeather >= weatherBackoffMs) {
      dashboard::WeatherData next = {};
      String wErr;
      if (weather_.fetchOpenMeteo(cfg, next, wErr) || weather_.fetchWttr(cfg, next, wErr)) {
        char moonPhase[16] = {0};
        int moonIllum = -1;
        String moonErr;
        if (weather_.fetchMoonWttr(cfg, moonPhase, moonIllum, moonErr)) {
          strncpy(next.moonPhase, moonPhase, sizeof(next.moonPhase) - 1);
          next.moonPhase[sizeof(next.moonPhase) - 1] = '\0';
          next.moonIllumPct = moonIllum;
        }
        store_.setWeather(next);
        weatherBackoffMs = 900000;
      } else if (wErr.length()) {
        dashboard::WeatherData cur = store_.weather();
        strncpy(cur.lastError, wErr.c_str(), sizeof(cur.lastError) - 1);
        cur.lastError[sizeof(cur.lastError) - 1] = '\0';
        store_.setWeather(cur);
        weatherBackoffMs = 20000;
      }
      lastWeather = now;
    }

    if ((now - lastSingreh >= singrehBackoffMs) || singrehForceRefresh) {
      bool strict = singrehStrictSelect;
      singrehForceRefresh = false;
      singrehStrictSelect = false;

      dashboard::SingrehData next = {};
      String sErr;
      if (singreh_.fetch(next, sErr, strict)) {
        store_.setSingreh(next);
        singrehBackoffMs = next.valid ? 600000 : 60000;
      } else {
        dashboard::SingrehData cur = store_.singreh();
        if (sErr.length()) {
          strncpy(cur.lastError, sErr.c_str(), sizeof(cur.lastError) - 1);
          cur.lastError[sizeof(cur.lastError) - 1] = '\0';
        }
        store_.setSingreh(cur);
        singrehBackoffMs = 60000;
      }
      lastSingreh = now;
    }

    if (now - lastAstro >= astroBackoffMs) {
      dashboard::AstroData next = {};
      String aErr;
      if (astro_.fetch(cfg, next, aErr)) {
        store_.setAstro(next);
        astroBackoffMs = 21600000;
      } else {
        dashboard::AstroData cur = store_.astro();
        if (aErr.length()) {
          strncpy(cur.lastError, aErr.c_str(), sizeof(cur.lastError) - 1);
          cur.lastError[sizeof(cur.lastError) - 1] = '\0';
        }
        store_.setAstro(cur);
        astroBackoffMs = 300000;
      }
      lastAstro = now;
    }

    if (now - lastReserv >= reservBackoffMs) {
      String rErr;
      if (reserv_.fetch(rErr)) {
        reservBackoffMs = 1800000;
      } else {
        store_.setReservatoriosError(rErr.c_str());
        reservBackoffMs = 300000;
      }
      lastReserv = now;
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

}  // namespace dashboard
