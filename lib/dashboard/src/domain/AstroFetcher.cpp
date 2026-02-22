#include "dashboard/domain/AstroFetcher.h"

#include <ArduinoJson.h>
#include <WiFi.h>

#include "dashboard/domain/MoonCalc.h"
#include "dashboard/domain/TimeUtils.h"

namespace dashboard::domain {

static const char *planetStatusFromAltAz(float alt, float az, bool aboveHorizon) {
  if (aboveHorizon && alt >= 5.0f) return "VIS AGORA";
  if (alt >= -12.0f && az >= 60.0f && az <= 120.0f) return "AMANHECER";
  if (alt >= -12.0f && az >= 240.0f && az <= 300.0f) return "ENTARDECER";
  return "OFF";
}

static void loadAstroEventsFallback(char outEvents[5][28], char outDates[5][12], int &outCount) {
  struct EventRow {
    const char *date;
    const char *title;
  };
  static const EventRow rows[] = {
      {"28/02", "Mercurio maior elong."},
      {"14/03", "Eclipse lunar total"},
      {"22/04", "Pico Liridas"},
      {"12/08", "Pico Perseidas"},
      {"21/10", "Pico Orionidas"},
      {"05/11", "Superlua"},
      {"13/12", "Pico Geminidas"}};

  struct tm ti;
  if (!getLocalTime(&ti, 20)) {
    outCount = 0;
    return;
  }
  int mdNow = (ti.tm_mon + 1) * 100 + ti.tm_mday;

  outCount = 0;
  for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]) && outCount < 5; ++i) {
    int d = 0, m = 0;
    if (sscanf(rows[i].date, "%d/%d", &d, &m) != 2) continue;
    int md = m * 100 + d;
    if (md < mdNow) continue;
    strncpy(outDates[outCount], rows[i].date, 11);
    outDates[outCount][11] = '\0';
    strncpy(outEvents[outCount], rows[i].title, 27);
    outEvents[outCount][27] = '\0';
    outCount++;
  }

  if (outCount == 0) {
    for (int i = 0; i < 5 && i < (int)(sizeof(rows) / sizeof(rows[0])); ++i) {
      strncpy(outDates[i], rows[i].date, 11);
      outDates[i][11] = '\0';
      strncpy(outEvents[i], rows[i].title, 27);
      outEvents[i][27] = '\0';
    }
    outCount = 5;
  }
}

bool AstroFetcher::fetch(const dashboard::AppConfig &cfg, dashboard::AstroData &out, String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "ASTRO: sem WiFi";
    return false;
  }

  String sunPayload;
  String sunErr;
  String sunUrl = "https://api.sunrise-sunset.org/json?lat=" + String(cfg.weatherLat, 5) +
                  "&lng=" + String(cfg.weatherLon, 5) +
                  "&date=today&formatted=0&tzid=America/Sao_Paulo";
  if (!http_.getJson(sunUrl, sunPayload, sunErr)) {
    errOut = "ASTRO sun: " + sunErr;
    return false;
  }

  JsonDocument sunDoc;
  if (deserializeJson(sunDoc, sunPayload)) {
    errOut = "ASTRO sun parse";
    store_.recordFailure(dashboard::FAIL_PARSE, "SUN parse");
    return false;
  }
  if (String((const char *)(sunDoc["status"] | "")) != "OK") {
    errOut = "ASTRO sun status";
    return false;
  }

  JsonObject rs = sunDoc["results"];
  if (rs.isNull()) {
    errOut = "ASTRO sun campos";
    return false;
  }

  memset(&out, 0, sizeof(out));
  out.valid = true;
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["sunrise"] | "")), out.sunrise);
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["sunset"] | "")), out.sunset);
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["civil_twilight_begin"] | "")),
                                         out.civilBegin);
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["civil_twilight_end"] | "")), out.civilEnd);
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["nautical_twilight_begin"] | "")),
                                         out.nautBegin);
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["nautical_twilight_end"] | "")), out.nautEnd);
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["astronomical_twilight_begin"] | "")),
                                         out.astroBegin);
  dashboard::domain::timeutils::isoToHHMM(String((const char *)(rs["astronomical_twilight_end"] | "")),
                                         out.astroEnd);
  uint32_t daySec = rs["day_length"] | 0;
  dashboard::domain::timeutils::formatDayLength(daySec, out.dayLength);

  if (dashboard::domain::timeutils::isClockValid()) {
    time_t nowLocal = time(nullptr);
    dashboard::domain::moon::calcMoonPhaseNow(nowLocal, out.moonPhase, out.moonIllumPct);
    out.moonAgeDays = dashboard::domain::moon::calcMoonAgeDays(nowLocal);
  } else {
    strcpy(out.moonPhase, "--");
    out.moonIllumPct = -1;
    out.moonAgeDays = NAN;
  }

  const char *planetNames[5] = {"Mercury", "Venus", "Mars", "Jupiter", "Saturn"};
  for (int i = 0; i < 5; ++i) {
    strcpy(out.planetStatus[i], "OFF");
  }

  String vpPayload;
  String vpErr;
  String vpUrl = "https://api.visibleplanets.dev/v3?latitude=" + String(cfg.weatherLat, 5) +
                 "&longitude=" + String(cfg.weatherLon, 5) + "&aboveHorizon=false";
  if (http_.getJson(vpUrl, vpPayload, vpErr)) {
    JsonDocument vpDoc;
    if (!deserializeJson(vpDoc, vpPayload)) {
      JsonArray arr = vpDoc["data"].as<JsonArray>();
      for (JsonObject obj : arr) {
        const char *name = obj["name"] | "";
        float alt = obj["altitude"] | NAN;
        float az = obj["azimuth"] | NAN;
        bool above = obj["aboveHorizon"] | false;
        for (int i = 0; i < 5; ++i) {
          if (strcmp(name, planetNames[i]) == 0) {
            strncpy(out.planetStatus[i], planetStatusFromAltAz(alt, az, above), 13);
            out.planetStatus[i][13] = '\0';
            break;
          }
        }
      }
    }
  }

  loadAstroEventsFallback(out.eventTitle, out.eventDate, out.eventCount);

  out.lastSuccessMs = millis();
  strncpy(out.source, "Sunrise+VisibleP", sizeof(out.source) - 1);
  out.source[sizeof(out.source) - 1] = '\0';
  out.lastError[0] = '\0';
  return true;
}

}  // namespace dashboard::domain

