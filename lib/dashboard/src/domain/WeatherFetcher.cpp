#include "dashboard/domain/WeatherFetcher.h"

#include <ArduinoJson.h>
#include <WiFi.h>

#include "dashboard/core/StringUtils.h"
#include "dashboard/domain/MoonCalc.h"
#include "dashboard/domain/TimeUtils.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace dashboard::domain {

const char *WeatherFetcher::weatherCodePt(int code) {
  if (code == 0) return "Ceu limpo";
  if (code == 1) return "Pred. limpo";
  if (code == 2) return "Parcial nublado";
  if (code == 3) return "Nublado";
  if (code == 45 || code == 48) return "Nevoeiro";
  if (code >= 51 && code <= 67) return "Garoa/chuva";
  if (code >= 71 && code <= 77) return "Neve";
  if (code >= 80 && code <= 82) return "Pancadas";
  if (code >= 95) return "Trovoada";
  return "Tempo variavel";
}

bool WeatherFetcher::fetchOpenMeteo(const dashboard::AppConfig &cfg, dashboard::WeatherData &out,
                                   String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "WEA: sem WiFi";
    return false;
  }
  String payload;
  String urlHttps =
      "https://api.open-meteo.com/v1/forecast?latitude=" + String(cfg.weatherLat, 6) +
      "&longitude=" + String(cfg.weatherLon, 6) +
      "&current=temperature_2m,apparent_temperature,relative_humidity_2m,precipitation,"
      "rain,weather_code,surface_pressure,wind_speed_10m,wind_direction_10m,uv_index"
      "&hourly=temperature_2m,precipitation_probability&daily=sunrise,sunset"
      "&timezone=auto&forecast_days=3";
  String urlHttp = urlHttps;
  urlHttp.replace("https://", "http://");

  // Tenta HTTPS com retry curto. Se falhar, cai para HTTP.
  String e1, e2;
  if (!http_.getJson(urlHttps, payload, e1)) {
    vTaskDelay(pdMS_TO_TICKS(120));
    if (!http_.getJson(urlHttps, payload, e2)) {
      String e3;
      if (!http_.getJsonPlain(urlHttp, payload, e3)) {
        errOut = "WEA: " + e1 + " | " + e2 + " | " + e3;
        return false;
      }
    }
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "WEA parse";
    store_.recordFailure(dashboard::FAIL_PARSE, "WEA parse");
    return false;
  }

  JsonObject cur = doc["current"];
  if (cur.isNull()) {
    errOut = "WEA current";
    return false;
  }

  memset(&out, 0, sizeof(out));
  out.valid = true;
  out.tempC = cur["temperature_2m"] | NAN;
  out.feelsC = cur["apparent_temperature"] | NAN;
  out.humidity = cur["relative_humidity_2m"] | NAN;
  out.windKmh = cur["wind_speed_10m"] | NAN;
  out.windDirDeg = cur["wind_direction_10m"] | NAN;
  out.pressureHpa = cur["surface_pressure"] | NAN;
  out.precipMm = cur["precipitation"] | NAN;
  out.uv = cur["uv_index"] | NAN;
  int weatherCode = cur["weather_code"] | -1;
  strncpy(out.condition, weatherCodePt(weatherCode), sizeof(out.condition) - 1);
  out.condition[sizeof(out.condition) - 1] = '\0';

  // forecast curta: agora+3h, +6h, +9h, +12h
  JsonArray times = doc["hourly"]["time"].as<JsonArray>();
  JsonArray temps = doc["hourly"]["temperature_2m"].as<JsonArray>();
  JsonArray rainP = doc["hourly"]["precipitation_probability"].as<JsonArray>();
  const char *currentTime = cur["time"] | "";
  int idx0 = -1;
  for (int i = 0; i < (int)times.size(); ++i) {
    const char *ts = times[i] | "";
    if (strcmp(ts, currentTime) == 0) {
      idx0 = i;
      break;
    }
  }
  if (idx0 < 0) idx0 = 0;
  for (int k = 0; k < 4; ++k) {
    int idx = idx0 + ((k + 1) * 3);
    if (idx >= (int)times.size() || idx >= (int)temps.size() || idx >= (int)rainP.size()) {
      strcpy(out.hourLabel[k], "--:--");
      out.hourTemp[k] = NAN;
      out.hourRain[k] = NAN;
    } else {
      const char *ts = times[idx] | "";
      dashboard::domain::timeutils::trimHour(ts, out.hourLabel[k]);
      out.hourTemp[k] = temps[idx] | NAN;
      out.hourRain[k] = rainP[idx] | NAN;
    }
  }

  out.rainProbPct = out.hourRain[0];
  if (isnan(out.rainProbPct)) out.rainProbPct = 0.0f;

  JsonArray sunrise = doc["daily"]["sunrise"].as<JsonArray>();
  JsonArray sunset = doc["daily"]["sunset"].as<JsonArray>();
  if (sunrise.size() > 0) {
    const char *sr = sunrise[0] | "";
    dashboard::domain::timeutils::trimHour(sr, out.sunrise);
  } else {
    strcpy(out.sunrise, "--:--");
  }
  if (sunset.size() > 0) {
    const char *ss = sunset[0] | "";
    dashboard::domain::timeutils::trimHour(ss, out.sunset);
  } else {
    strcpy(out.sunset, "--:--");
  }

  if (dashboard::domain::timeutils::isClockValid()) {
    time_t nowLocal = time(nullptr);
    dashboard::domain::moon::calcMoonPhaseNow(nowLocal, out.moonPhase, out.moonIllumPct);
  } else {
    strcpy(out.moonPhase, "--");
    out.moonIllumPct = -1;
  }

  out.lastSuccessMs = millis();
  out.lastError[0] = '\0';
  return true;
}

bool WeatherFetcher::fetchWttrPayload(const dashboard::AppConfig &cfg, String &payload, String &errOut) {
  String city = cfg.weatherCity.length() ? cfg.weatherCity : "Goiania";
  String cityEnc = dashboard::strings::urlEncode(city);
  String urlHttps = "https://wttr.in/" + cityEnc + "?format=j1";
  String urlHttp = "http://wttr.in/" + cityEnc + "?format=j1";

  String e1, e2;
  if (!http_.getJson(urlHttps, payload, e1)) {
    vTaskDelay(pdMS_TO_TICKS(120));
    if (!http_.getJson(urlHttps, payload, e2)) {
      String e3;
      if (!http_.getJsonPlain(urlHttp, payload, e3)) {
        errOut = "WTTR: " + e1 + " | " + e2 + " | " + e3;
        return false;
      }
    }
  }
  return true;
}

bool WeatherFetcher::fetchWttr(const dashboard::AppConfig &cfg, dashboard::WeatherData &out, String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "WTTR: sem WiFi";
    return false;
  }
  String payload;
  if (!fetchWttrPayload(cfg, payload, errOut)) return false;

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "WTTR parse";
    store_.recordFailure(dashboard::FAIL_PARSE, "WTTR parse");
    return false;
  }

  JsonObject cur = doc["current_condition"][0];
  JsonObject day0 = doc["weather"][0];
  if (cur.isNull() || day0.isNull()) {
    errOut = "WTTR campos";
    return false;
  }

  memset(&out, 0, sizeof(out));
  out.valid = true;
  out.tempC = String((const char *)(cur["temp_C"] | "")).toFloat();
  out.feelsC = String((const char *)(cur["FeelsLikeC"] | "")).toFloat();
  out.humidity = String((const char *)(cur["humidity"] | "")).toFloat();
  out.windKmh = String((const char *)(cur["windspeedKmph"] | "")).toFloat();
  out.windDirDeg = String((const char *)(cur["winddirDegree"] | "")).toFloat();
  out.pressureHpa = String((const char *)(cur["pressure"] | "")).toFloat();
  out.precipMm = String((const char *)(cur["precipMM"] | "")).toFloat();
  out.uv = String((const char *)(cur["uvIndex"] | "")).toFloat();
  out.rainProbPct = 0.0f;

  const char *desc = cur["weatherDesc"][0]["value"] | "Tempo variavel";
  strncpy(out.condition, desc, sizeof(out.condition) - 1);
  out.condition[sizeof(out.condition) - 1] = '\0';

  JsonObject astro = day0["astronomy"][0];
  dashboard::domain::timeutils::parseAmPmTo24(astro["sunrise"] | "", out.sunrise);
  dashboard::domain::timeutils::parseAmPmTo24(astro["sunset"] | "", out.sunset);
  const char *mp = astro["moon_phase"] | "";
  strncpy(out.moonPhase, mp, sizeof(out.moonPhase) - 1);
  out.moonPhase[sizeof(out.moonPhase) - 1] = '\0';
  out.moonIllumPct = String((const char *)(astro["moon_illumination"] | "0")).toInt();

  JsonArray hArr = day0["hourly"].as<JsonArray>();
  for (int i = 0; i < 4; ++i) {
    out.hourTemp[i] = NAN;
    out.hourRain[i] = NAN;
    strcpy(out.hourLabel[i], "--:--");
  }
  for (int k = 0; k < 4 && k < (int)hArr.size(); ++k) {
    JsonObject h = hArr[k];
    int t = String((const char *)(h["time"] | "0")).toInt();
    int hh = t / 100;
    snprintf(out.hourLabel[k], 6, "%02d:00", hh);
    out.hourTemp[k] = String((const char *)(h["tempC"] | "")).toFloat();
    out.hourRain[k] = String((const char *)(h["chanceofrain"] | "")).toFloat();
    if (!isnan(out.hourRain[k]) && out.hourRain[k] > out.rainProbPct) out.rainProbPct = out.hourRain[k];
  }

  if ((out.moonPhase[0] == '\0' || out.moonIllumPct <= 0) && dashboard::domain::timeutils::isClockValid()) {
    time_t nowLocal = time(nullptr);
    dashboard::domain::moon::calcMoonPhaseNow(nowLocal, out.moonPhase, out.moonIllumPct);
  } else if (out.moonPhase[0] == '\0' || out.moonIllumPct <= 0) {
    strcpy(out.moonPhase, "--");
    out.moonIllumPct = -1;
  }

  out.lastSuccessMs = millis();
  out.lastError[0] = '\0';
  return true;
}

bool WeatherFetcher::fetchMoonWttr(const dashboard::AppConfig &cfg, char outPhase[16], int &outIllumPct,
                                  String &errOut) {
  String payload;
  if (!fetchWttrPayload(cfg, payload, errOut)) {
    errOut = "MOON: " + errOut;
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "MOON parse";
    store_.recordFailure(dashboard::FAIL_PARSE, "MOON parse");
    return false;
  }

  JsonObject astro = doc["weather"][0]["astronomy"][0];
  if (astro.isNull()) {
    errOut = "MOON campos";
    return false;
  }

  const char *mp = astro["moon_phase"] | "";
  int illum = String((const char *)(astro["moon_illumination"] | "-1")).toInt();
  if (mp[0] == '\0' || illum < 0) {
    errOut = "MOON vazio";
    return false;
  }

  strncpy(outPhase, mp, 15);
  outPhase[15] = '\0';
  outIllumPct = illum;
  return true;
}

}  // namespace dashboard::domain

