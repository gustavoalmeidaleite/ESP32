#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>

#include "dashboard/core/ConfigStore.h"

namespace dashboard::services {

class PortalService {
 public:
  explicit PortalService(dashboard::ConfigStore &config) : config_(config) {}

  void start();
  void stop();
  void loop();

  bool active() const { return active_; }
  String apSsid() const { return apSsid_; }
  String apPass() const { return apPass_; }
  IPAddress apIp() const { return apIp_; }

  // When non-zero, caller should restart after this millis().
  uint32_t pendingRestartAtMs() const { return pendingRestartAtMs_; }
  void clearPendingRestart() { pendingRestartAtMs_ = 0; }

 private:
  dashboard::ConfigStore &config_;
  WebServer server_{80};
  DNSServer dns_;

  bool active_ = false;
  uint32_t startMs_ = 0;
  uint32_t pendingRestartAtMs_ = 0;

  String apSsid_;
  String apPass_;
  IPAddress apIp_ = IPAddress(192, 168, 4, 1);

  static constexpr uint32_t kTimeoutMs = 5UL * 60UL * 1000UL;

  static String makeApSsid();
  static String makeApPass();

  String pageHtml(const String &msg);
  void sendRoot(const String &msg = "");

  void handleCaptive();
  void handleSave();
  void handleClearWifi();
};

}  // namespace dashboard::services

