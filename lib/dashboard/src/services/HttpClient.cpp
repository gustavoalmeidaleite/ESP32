#include "dashboard/services/HttpClient.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>

namespace dashboard::services {

dashboard::ApiEndpointId HttpClient::endpointFromUrl(const String &url) {
  if (url.indexOf("awesomeapi") >= 0) return dashboard::API_AWESOME;
  if (url.indexOf("binance.com") >= 0) return dashboard::API_BINANCE;
  if (url.indexOf("finance.yahoo.com") >= 0) return dashboard::API_YAHOO;
  if (url.indexOf("open-meteo.com") >= 0) return dashboard::API_OPEN_METEO;
  if (url.indexOf("wttr.in") >= 0) return dashboard::API_WTTR;
  if (url.indexOf("ana.gov.br") >= 0) return dashboard::API_SINGREH;
  if (url.indexOf("sunrise-sunset.org") >= 0) return dashboard::API_SUNRISE;
  if (url.indexOf("visibleplanets.dev") >= 0) return dashboard::API_VISIBLE_PLANETS;
  if (url.indexOf("ons-aws-prod-opendata") >= 0) return dashboard::API_ONS;
  return dashboard::API_OTHER;
}

const char *HttpClient::endpointShortName(dashboard::ApiEndpointId id) {
  switch (id) {
    case dashboard::API_AWESOME:
      return "FX";
    case dashboard::API_BINANCE:
      return "BTC";
    case dashboard::API_YAHOO:
      return "YF";
    case dashboard::API_OPEN_METEO:
      return "WEA";
    case dashboard::API_WTTR:
      return "WTTR";
    case dashboard::API_SINGREH:
      return "SING";
    case dashboard::API_SUNRISE:
      return "SUN";
    case dashboard::API_VISIBLE_PLANETS:
      return "PLAN";
    case dashboard::API_ONS:
      return "ONS";
    default:
      return "OTH";
  }
}

bool HttpClient::getJson(const String &url, String &payload, String &errOut) {
  dashboard::ApiEndpointId ep = endpointFromUrl(url);
  uint32_t t0 = millis();
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  if (!http.begin(client, url)) {
    errOut = "HTTP begin falhou";
    uint32_t dt = millis() - t0;
    store_.recordApiResult(ep, -1, dt, false, errOut);
    store_.recordFailure(dashboard::FAIL_DNS, String(endpointShortName(ep)) + " begin");
    return false;
  }

  http.setUserAgent("ESP32-TFT-Market/solid-1.0");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(ep == dashboard::API_SINGREH ? 12000 : 5000);
  http.addHeader("Accept", "application/json");

  int code = http.GET();
  if (code != 200) {
    errOut = "HTTP " + String(code);
    uint32_t dt = millis() - t0;
    store_.recordApiResult(ep, code, dt, false, errOut);
    store_.recordFailure(code == -11 ? dashboard::FAIL_TIMEOUT : dashboard::FAIL_HTTP,
                         String(endpointShortName(ep)) + " " + errOut);
    http.end();
    return false;
  }

  payload = http.getString();
  uint32_t dt = millis() - t0;
  store_.recordApiResult(ep, code, dt, true, "");
  http.end();
  return true;
}

bool HttpClient::getJsonPlain(const String &url, String &payload, String &errOut) {
  dashboard::ApiEndpointId ep = endpointFromUrl(url);
  uint32_t t0 = millis();

  HTTPClient http;
  if (!http.begin(url)) {
    errOut = "HTTP begin falhou";
    uint32_t dt = millis() - t0;
    store_.recordApiResult(ep, -1, dt, false, errOut);
    store_.recordFailure(dashboard::FAIL_DNS, String(endpointShortName(ep)) + " begin");
    return false;
  }

  http.setUserAgent("ESP32-TFT-Market/solid-1.0");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(ep == dashboard::API_SINGREH ? 12000 : 5000);
  http.addHeader("Accept", "application/json");

  int code = http.GET();
  if (code != 200) {
    errOut = "HTTP " + String(code);
    uint32_t dt = millis() - t0;
    store_.recordApiResult(ep, code, dt, false, errOut);
    store_.recordFailure(code == -11 ? dashboard::FAIL_TIMEOUT : dashboard::FAIL_HTTP,
                         String(endpointShortName(ep)) + " " + errOut);
    http.end();
    return false;
  }

  payload = http.getString();
  uint32_t dt = millis() - t0;
  store_.recordApiResult(ep, code, dt, true, "");
  http.end();
  return true;
}

}  // namespace dashboard::services

