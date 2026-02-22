#include "dashboard/services/PortalService.h"

#include <WiFi.h>

#include "dashboard/core/StringUtils.h"

namespace dashboard::services {

String PortalService::makeApSsid() {
  uint64_t mac = ESP.getEfuseMac();
  uint8_t b4 = (uint8_t)((mac >> 8) & 0xFF);
  uint8_t b5 = (uint8_t)(mac & 0xFF);
  char buf[24];
  snprintf(buf, sizeof(buf), "ESP32-SETUP-%02X%02X", b4, b5);
  return String(buf);
}

String PortalService::makeApPass() {
  uint64_t mac = ESP.getEfuseMac();
  uint32_t tail = (uint32_t)(mac & 0xFFFFFFFFULL);
  char buf[16];
  snprintf(buf, sizeof(buf), "CFG%08lX", (unsigned long)tail);
  return String(buf);
}

String PortalService::pageHtml(const String &msg) {
  dashboard::AppConfig cfg = config_.get();

  String html;
  html.reserve(1800);
  html += "<!doctype html><html><head><meta charset='utf-8'>"
          "<meta name='viewport' content='width=device-width,initial-scale=1'>"
          "<title>Config ESP32 Dashboard</title>"
          "<style>"
          "body{font-family:system-ui,-apple-system,Segoe UI,Roboto,Arial,sans-serif;margin:16px;"
          "max-width:720px}"
          "h1{font-size:20px;margin:0 0 12px}"
          ".msg{padding:10px;border-radius:10px;background:#f2f4f7;margin:12px 0}"
          "label{display:block;font-size:12px;margin:12px 0 6px;color:#444}"
          "input{width:100%;padding:12px;border:1px solid #cfd6dd;border-radius:10px;font-size:14px}"
          "button{margin-top:14px;padding:12px 14px;border:0;border-radius:10px;"
          "background:#111;color:#fff;font-size:14px}"
          ".row{display:flex;gap:12px}.row>div{flex:1}"
          ".sub{font-size:12px;color:#666;margin-top:6px}"
          "</style></head><body>";
  html += "<h1>Config do Dashboard</h1>";
  if (msg.length()) html += "<div class='msg'>" + dashboard::strings::htmlEscape(msg) + "</div>";
  html += "<form method='POST' action='/save'>";
  html += "<label>Wi‑Fi SSID</label>";
  String ssidVal = cfg.wifiSsid.length() ? cfg.wifiSsid : WiFi.SSID();
  html += "<input name='ssid' value='" + dashboard::strings::htmlEscape(ssidVal) +
          "' autocomplete='off'>";
  html += "<label>Wi‑Fi senha</label>";
  html +=
      "<input type='password' name='pass' value='' autocomplete='new-password' "
      "placeholder='(deixe vazio para manter)'>";
  html += "<div class='sub'>A senha não é exibida por segurança.</div>";

  html += "<label>Cidade (wttr.in)</label>";
  html += "<input name='city' value='" + dashboard::strings::htmlEscape(cfg.weatherCity) +
          "' autocomplete='off'>";
  html += "<div class='row'><div>";
  html += "<label>Latitude (Open‑Meteo)</label>";
  html += "<input name='lat' value='" + String(cfg.weatherLat, 5) + "' autocomplete='off'>";
  html += "</div><div>";
  html += "<label>Longitude (Open‑Meteo)</label>";
  html += "<input name='lon' value='" + String(cfg.weatherLon, 5) + "' autocomplete='off'>";
  html += "</div></div>";

  html += "<label>TZ (POSIX, opcional)</label>";
  html += "<input name='tz' value='" + dashboard::strings::htmlEscape(cfg.tzPosix) +
          "' autocomplete='off'>";
  html += "<button type='submit'>Salvar e reiniciar</button>";
  html += "</form>";

  html += "<form method='POST' action='/clearwifi'>";
  html += "<button type='submit' style='background:#a00000'>Apagar Wi‑Fi</button>";
  html += "</form>";

  html += "</body></html>";
  return html;
}

void PortalService::sendRoot(const String &msg) {
  server_.send(200, "text/html; charset=utf-8", pageHtml(msg));
}

void PortalService::handleCaptive() { sendRoot(); }

void PortalService::handleSave() {
  dashboard::AppConfig cfg = config_.get();

  String ssid = server_.arg("ssid");
  String pass = server_.arg("pass");
  String city = server_.arg("city");
  String latS = server_.arg("lat");
  String lonS = server_.arg("lon");
  String tz = server_.arg("tz");
  ssid.trim();
  city.trim();
  latS.trim();
  lonS.trim();
  tz.trim();

  String err;
  float lat = cfg.weatherLat;
  float lon = cfg.weatherLon;
  bool latProvided = latS.length();
  bool lonProvided = lonS.length();
  if (latProvided && !dashboard::strings::parseFloatField(latS, lat)) err += "Latitude inválida. ";
  if (lonProvided && !dashboard::strings::parseFloatField(lonS, lon)) err += "Longitude inválida. ";

  if (err.length()) {
    sendRoot(err);
    return;
  }

  bool changed = false;
  String oldSsid = cfg.wifiSsid;
  String oldPass = cfg.wifiPass;
  if (ssid.length()) {
    if (ssid != oldSsid) {
      cfg.wifiSsid = ssid;
      changed = true;
      if (!pass.length()) cfg.wifiPass = "";
    }
    if (pass.length() && pass != oldPass) {
      cfg.wifiPass = pass;
      changed = true;
    }
  }
  if (city.length()) {
    if (city != cfg.weatherCity) changed = true;
    cfg.weatherCity = city;
  }
  if (latProvided && lat != cfg.weatherLat) {
    cfg.weatherLat = lat;
    changed = true;
  }
  if (lonProvided && lon != cfg.weatherLon) {
    cfg.weatherLon = lon;
    changed = true;
  }
  if (tz.length() && tz != cfg.tzPosix) {
    cfg.tzPosix = tz;
    changed = true;
  }

  if (changed) {
    config_.set(cfg);
    config_.save();
  }

  sendRoot("Config salva. Reiniciando...");
  pendingRestartAtMs_ = millis() + 1100;
}

void PortalService::handleClearWifi() {
  config_.clearWifi();
  sendRoot("Wi‑Fi apagado. Reiniciando...");
  pendingRestartAtMs_ = millis() + 1100;
}

void PortalService::start() {
  if (active_) return;

  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP);

  apSsid_ = makeApSsid();
  apPass_ = makeApPass();
  WiFi.softAP(apSsid_.c_str(), apPass_.c_str());
  apIp_ = WiFi.softAPIP();

  dns_.start(53, "*", apIp_);

  server_.on("/", HTTP_GET, [this]() { handleCaptive(); });
  server_.on("/save", HTTP_POST, [this]() { handleSave(); });
  server_.on("/clearwifi", HTTP_POST, [this]() { handleClearWifi(); });
  server_.on("/generate_204", HTTP_GET, [this]() { handleCaptive(); });
  server_.on("/hotspot-detect.html", HTTP_GET, [this]() { handleCaptive(); });
  server_.on("/fwlink", HTTP_GET, [this]() { handleCaptive(); });
  server_.onNotFound([this]() { handleCaptive(); });

  server_.begin();
  active_ = true;
  startMs_ = millis();
}

void PortalService::stop() {
  if (!active_) return;
  dns_.stop();
  server_.stop();
  server_.close();
  WiFi.softAPdisconnect(false);

  active_ = false;
  apSsid_ = "";
  apPass_ = "";
}

void PortalService::loop() {
  if (!active_) return;
  dns_.processNextRequest();
  server_.handleClient();

  if ((millis() - startMs_) > kTimeoutMs) stop();
}

}  // namespace dashboard::services

