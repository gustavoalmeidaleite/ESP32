#include "dashboard/services/SystemService.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

namespace dashboard::services {

const char *SystemService::resetReasonName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:
      return "POWERON";
    case ESP_RST_SW:
      return "SW";
    case ESP_RST_PANIC:
      return "PANIC";
    case ESP_RST_INT_WDT:
      return "INT_WDT";
    case ESP_RST_TASK_WDT:
      return "TASK_WDT";
    case ESP_RST_WDT:
      return "WDT";
    case ESP_RST_DEEPSLEEP:
      return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:
      return "BROWNOUT";
    default:
      return "OTHER";
  }
}

void SystemService::updateWifiMetrics(dashboard::SystemMetrics &s) {
  s.wifiStatus = WiFi.status();
  s.rssi = (s.wifiStatus == WL_CONNECTED) ? WiFi.RSSI() : -127;
  String ssid = WiFi.SSID();
  String ip = WiFi.localIP().toString();
  String gw = WiFi.gatewayIP().toString();
  String dns = WiFi.dnsIP().toString();
  String mac = WiFi.macAddress();
  strncpy(s.ssid, ssid.c_str(), sizeof(s.ssid) - 1);
  strncpy(s.ip, ip.c_str(), sizeof(s.ip) - 1);
  strncpy(s.gw, gw.c_str(), sizeof(s.gw) - 1);
  strncpy(s.dns, dns.c_str(), sizeof(s.dns) - 1);
  strncpy(s.mac, mac.c_str(), sizeof(s.mac) - 1);
  s.ssid[sizeof(s.ssid) - 1] = '\0';
  s.ip[sizeof(s.ip) - 1] = '\0';
  s.gw[sizeof(s.gw) - 1] = '\0';
  s.dns[sizeof(s.dns) - 1] = '\0';
  s.mac[sizeof(s.mac) - 1] = '\0';
}

void SystemService::begin(dashboard::DataStore &store) {
  Preferences prefs;
  prefs.begin("sys", false);
  bootCount_ = prefs.getUInt("boot_count", 0) + 1;
  prefs.putUInt("boot_count", bootCount_);
  prefs.end();

  strncpy(resetReason_, resetReasonName(esp_reset_reason()), sizeof(resetReason_) - 1);
  resetReason_[sizeof(resetReason_) - 1] = '\0';

  dashboard::SystemMetrics m = {};
  m.bootCount = bootCount_;
  strncpy(m.resetReason, resetReason_, sizeof(m.resetReason) - 1);
  m.resetReason[sizeof(m.resetReason) - 1] = '\0';
  m.bootMs = millis();
  store.setSystem(m);
}

void SystemService::collect(dashboard::DataStore &store) {
  dashboard::SystemMetrics next = {};
  next.bootMs = millis();
  next.freeHeap = ESP.getFreeHeap();
  next.minFreeHeap = ESP.getMinFreeHeap();
  next.heapSize = ESP.getHeapSize();
  next.largestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  next.psramSize = ESP.getPsramSize();
  next.psramFree = ESP.getFreePsram();
  next.flashSize = ESP.getFlashChipSize();
  next.sketchSize = ESP.getSketchSize();
  next.cpuMhz = ESP.getCpuFreqMHz();
#if defined(CONFIG_IDF_TARGET_ESP32)
  next.cpuTempC = temperatureRead();
  next.tempSupported = true;
#else
  next.cpuTempC = NAN;
  next.tempSupported = false;
#endif

  next.bootCount = bootCount_;
  strncpy(next.resetReason, resetReason_, sizeof(next.resetReason) - 1);
  next.resetReason[sizeof(next.resetReason) - 1] = '\0';
  updateWifiMetrics(next);

  store.setSystem(next);
}

}  // namespace dashboard::services

