#include "dashboard/core/ConfigStore.h"

namespace dashboard {

void ConfigStore::setDefaults() {
  AppConfig next;
  next.wifiSsid = "";
  next.wifiPass = "";
  next.weatherCity = "Goiania";
  next.weatherLat = -16.6869f;
  next.weatherLon = -49.2648f;
  next.tzPosix = "BRT3";
  portENTER_CRITICAL(&mux_);
  cfg_ = next;
  portEXIT_CRITICAL(&mux_);
}

void ConfigStore::load() {
  Preferences prefs;
  prefs.begin("appcfg", true);
  uint32_t v = prefs.getUInt("v", 0);
  bool erase = prefs.getBool("erasewifi", false);

  AppConfig next;
  next.wifiSsid = "";
  next.wifiPass = "";
  next.weatherCity = "Goiania";
  next.weatherLat = -16.6869f;
  next.weatherLon = -49.2648f;
  next.tzPosix = "BRT3";
  if (v == kVersion) {
    next.wifiSsid = prefs.getString("ssid", next.wifiSsid);
    next.wifiPass = prefs.getString("pass", next.wifiPass);
    next.weatherCity = prefs.getString("city", next.weatherCity);
    next.weatherLat = prefs.getFloat("lat", next.weatherLat);
    next.weatherLon = prefs.getFloat("lon", next.weatherLon);
    next.tzPosix = prefs.getString("tz", next.tzPosix);
  }
  prefs.end();

  portENTER_CRITICAL(&mux_);
  cfg_ = next;
  eraseWifiFlag_ = erase;
  portEXIT_CRITICAL(&mux_);

  if (v != kVersion) save();  // grava defaults (e versiona)
}

void ConfigStore::save() {
  AppConfig snap;
  portENTER_CRITICAL(&mux_);
  snap = cfg_;
  portEXIT_CRITICAL(&mux_);

  Preferences prefs;
  prefs.begin("appcfg", false);
  prefs.putUInt("v", kVersion);
  prefs.putString("ssid", snap.wifiSsid);
  prefs.putString("pass", snap.wifiPass);
  prefs.putString("city", snap.weatherCity);
  prefs.putFloat("lat", snap.weatherLat);
  prefs.putFloat("lon", snap.weatherLon);
  prefs.putString("tz", snap.tzPosix);
  prefs.end();
}

void ConfigStore::clearWifi() {
  portENTER_CRITICAL(&mux_);
  cfg_.wifiSsid = "";
  cfg_.wifiPass = "";
  eraseWifiFlag_ = true;
  portEXIT_CRITICAL(&mux_);

  Preferences prefs;
  prefs.begin("appcfg", false);
  prefs.remove("ssid");
  prefs.remove("pass");
  prefs.putBool("erasewifi", true);
  prefs.end();
}

AppConfig ConfigStore::get() const {
  AppConfig snap;
  portENTER_CRITICAL(&mux_);
  snap = cfg_;
  portEXIT_CRITICAL(&mux_);
  return snap;
}

void ConfigStore::set(const AppConfig &next) {
  portENTER_CRITICAL(&mux_);
  cfg_ = next;
  portEXIT_CRITICAL(&mux_);
}

bool ConfigStore::consumeEraseWifiFlag() {
  bool shouldErase = false;
  portENTER_CRITICAL(&mux_);
  shouldErase = eraseWifiFlag_;
  eraseWifiFlag_ = false;
  portEXIT_CRITICAL(&mux_);
  if (!shouldErase) return false;

  Preferences prefs;
  prefs.begin("appcfg", false);
  prefs.remove("erasewifi");
  prefs.end();
  return true;
}

}  // namespace dashboard
