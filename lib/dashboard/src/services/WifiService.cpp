#include "dashboard/services/WifiService.h"

#include <WiFi.h>

namespace dashboard::services {

void WifiService::connectIfNeeded(const dashboard::AppConfig &cfg, bool portalActive, bool wizardActive,
                                  dashboard::DataStore &store) {
  if (portalActive) return;
  if (wizardActive) return;
  if (WiFi.status() == WL_CONNECTED) return;

  uint32_t now = millis();
  if (now - lastWifiTryMs_ < kWifiRetryIntervalMs) return;
  lastWifiTryMs_ = now;

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (cfg.wifiSsid.length()) {
    // Evita gravar SSID/senha no NVS default do WiFi (ficam só no appcfg).
    WiFi.persistent(false);
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  } else {
    // Compatibilidade: tenta usar credenciais já salvas pelo WiFi (firmwares anteriores).
    WiFi.persistent(true);
    WiFi.begin();
  }
  store.recordFailure(dashboard::FAIL_WIFI, "reconectando");
}

void WifiService::ensureTimeSynced(const dashboard::AppConfig &cfg) {
  if (WiFi.status() != WL_CONNECTED) return;
  if (timeSynced_) return;
  uint32_t nowMs = millis();
  if (nowMs - lastTimeSyncTryMs_ < kTimeSyncRetryMs) return;
  lastTimeSyncTryMs_ = nowMs;

  const char *tz = cfg.tzPosix.length() ? cfg.tzPosix.c_str() : "UTC0";
  configTzTime(tz, "pool.ntp.org", "time.nist.gov");
  struct tm ti;
  if (getLocalTime(&ti, 3000)) timeSynced_ = true;
}

void WifiService::resetTimeSync() { timeSynced_ = false; }

}  // namespace dashboard::services

