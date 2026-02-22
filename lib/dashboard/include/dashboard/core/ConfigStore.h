#pragma once

#include <Arduino.h>
#include <Preferences.h>

namespace dashboard {

struct AppConfig {
  String wifiSsid;
  String wifiPass;
  String weatherCity;
  float weatherLat;
  float weatherLon;
  String tzPosix;
};

class ConfigStore {
 public:
  void load();
  void save();
  void clearWifi();

  AppConfig get() const;
  void set(const AppConfig &next);

  // When true, caller should erase WiFi credentials stored by the WiFi stack (NVS default).
  bool consumeEraseWifiFlag();

 private:
  static constexpr uint32_t kVersion = 1;
  mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  AppConfig cfg_;
  bool eraseWifiFlag_ = false;

  void setDefaults();
};

}  // namespace dashboard
