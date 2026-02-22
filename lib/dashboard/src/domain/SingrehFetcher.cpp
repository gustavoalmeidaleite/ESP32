#include "dashboard/domain/SingrehFetcher.h"

#include <WiFi.h>

#include "dashboard/domain/TimeUtils.h"
#include "dashboard/domain/XmlUtils.h"

namespace dashboard::domain {

const char *const SingrehFetcher::kStationsGo_[SingrehFetcher::kStationCount_] = {
    "60642000",  // CAPTACAO JOAO LEITE (GOIANIA)
    "25090000",  // FAZENDA PACIENCIA - RIO VERMELHO (GOIAS)
    "25100000",  // BALNEARIO CACHOEIRA GRANDE - RIO VERMELHO (GOIAS)
    "20096000",  // PONTE DA DELEGACIA - RIO DAS ALMAS (PIRENOPOLIS)
    "20100000",  // JARAGUA - RIO DAS ALMAS
    "01749015",  // UHE ITUMBIARA PIRACANJUBA
    "20920080"   // UHE SERRA DA MESA BARRAMENTO
};

void SingrehFetcher::setPreferredIndex(int idx) {
  if (idx < 0) idx = 0;
  if (idx >= kStationCount_) idx = kStationCount_ - 1;
  preferredIndex_ = idx;
}

void SingrehFetcher::nextStation() { preferredIndex_ = (preferredIndex_ + 1) % kStationCount_; }

bool SingrehFetcher::fetchStationMeta(const char *stationCode, dashboard::SingrehData &out, String &errOut) {
  String url =
      "https://www.ana.gov.br/telemetria1ws/ServiceANA.asmx/HidroInventario?codEstDE=" +
      String(stationCode) + "&codEstATE=" + String(stationCode) +
      "&tpEst=&nmEst=&nmRio=&codSubBacia=&codBacia=&nmMunicipio=&nmEstado=&sgResp=&sgOper=&telemetrica=";
  String payload;
  if (!http_.getJson(url, payload, errOut)) {
    errOut = "SINGREH meta: " + errOut;
    return false;
  }
  String name = dashboard::domain::xmlutils::extractXmlTagValue(payload, "Nome");
  String city = dashboard::domain::xmlutils::extractXmlTagValue(payload, "nmMunicipio");
  String state = dashboard::domain::xmlutils::extractXmlTagValue(payload, "nmEstado");
  String river = dashboard::domain::xmlutils::extractXmlTagValue(payload, "RioNome");

  if (name.length() == 0) name = "Estacao " + String(stationCode);
  if (city.length() == 0) city = "GO";
  if (state.length() == 0) state = "GO";
  if (river.length() == 0) river = "Rio N/D";

  strncpy(out.stationCode, stationCode, sizeof(out.stationCode) - 1);
  out.stationCode[sizeof(out.stationCode) - 1] = '\0';
  strncpy(out.stationName, name.c_str(), sizeof(out.stationName) - 1);
  out.stationName[sizeof(out.stationName) - 1] = '\0';
  String cityUf = city + "-" + state.substring(0, 2);
  strncpy(out.stationCityUf, cityUf.c_str(), sizeof(out.stationCityUf) - 1);
  out.stationCityUf[sizeof(out.stationCityUf) - 1] = '\0';
  strncpy(out.riverName, river.c_str(), sizeof(out.riverName) - 1);
  out.riverName[sizeof(out.riverName) - 1] = '\0';
  return true;
}

bool SingrehFetcher::fetchSeriesForStation(const char *stationCode, dashboard::SingrehData &out,
                                          String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "SINGREH: sem WiFi";
    return false;
  }

  struct tm ti;
  if (!getLocalTime(&ti, 1000)) {
    errOut = "SINGREH: sem hora NTP";
    return false;
  }

  time_t now = mktime(&ti);
  time_t start = now - (72 * 3600);  // 72h
  struct tm tStart = *localtime(&start);
  struct tm tNow = *localtime(&now);
  char ds[16], de[16];
  strftime(ds, sizeof(ds), "%d/%m/%Y", &tStart);
  strftime(de, sizeof(de), "%d/%m/%Y", &tNow);

  String url =
      "https://www.ana.gov.br/telemetria1ws/ServiceANA.asmx/DadosHidrometeorologicosGerais?codEstacao=" +
      String(stationCode) + "&dataInicio=" + String(ds) + "&dataFim=" + String(de);
  String payload;
  if (!http_.getJson(url, payload, errOut)) {
    errOut = "SINGREH dados: " + errOut;
    return false;
  }
  if (payload.indexOf("<Error>") >= 0) {
    String msg = dashboard::domain::xmlutils::extractXmlTagValue(payload, "Error");
    errOut = "SINGREH dados: " + (msg.length() ? msg : String("sem dados"));
    return false;
  }

  float levelSamples[128];
  int levelCount = 0;
  float flowLast = NAN;
  float rain24 = 0.0f;
  float rain72 = 0.0f;
  String latestTime;

  int pos = 0;
  const String startTag = "<DadosHidrometereologicos";
  const String endTag = "</DadosHidrometereologicos>";
  while (true) {
    int a = payload.indexOf(startTag, pos);
    if (a < 0) break;
    int b = payload.indexOf('>', a);
    if (b < 0) break;
    int c = payload.indexOf(endTag, b);
    if (c < 0) break;
    String row = payload.substring(b + 1, c);
    pos = c + endTag.length();

    String dt = dashboard::domain::xmlutils::extractXmlTagValue(row, "DataHora");
    float level = dashboard::domain::xmlutils::parseXmlFloat(
        dashboard::domain::xmlutils::extractXmlTagValue(row, "NivelFinal"));
    if (isnan(level) || level <= -90.0f) {
      level = dashboard::domain::xmlutils::parseXmlFloat(
          dashboard::domain::xmlutils::extractXmlTagValue(row, "NivelSensor"));
    }
    float flow = dashboard::domain::xmlutils::parseXmlFloat(
        dashboard::domain::xmlutils::extractXmlTagValue(row, "VazaoFinal"));
    float rain = dashboard::domain::xmlutils::parseXmlFloat(
        dashboard::domain::xmlutils::extractXmlTagValue(row, "ChuvaFinal"));
    if (isnan(rain)) {
      rain = dashboard::domain::xmlutils::parseXmlFloat(
          dashboard::domain::xmlutils::extractXmlTagValue(row, "ChuvaAcumAdotada"));
    }
    if (isnan(rain) || rain < 0) rain = 0.0f;

    time_t tRow = dashboard::domain::xmlutils::parseDataHoraAna(dt);
    if (tRow > 0) {
      if ((now - tRow) <= (24 * 3600)) rain24 += rain;
      if ((now - tRow) <= (72 * 3600)) rain72 += rain;
    }

    if (!isnan(level) && level > -90.0f) {
      if (levelCount < 128) levelSamples[levelCount++] = level / 100.0f;  // cm -> m
      if (!latestTime.length() && dt.length() > 0) latestTime = dt;
      if (!isnan(flow) && flow > 0.0f && isnan(flowLast)) flowLast = flow;
    }
  }

  if (levelCount < 2) {
    errOut = "SINGREH: sem serie valida";
    return false;
  }

  out.levelM = levelSamples[0];
  out.deltaLevelM = levelSamples[0] - levelSamples[1];
  out.flowM3s = flowLast;
  out.rain24hMm = rain24;
  out.rain7dMm = rain72;
  out.levelHistCount = (levelCount > 48) ? 48 : levelCount;
  for (int i = 0; i < out.levelHistCount; ++i) {
    out.levelHist[i] = levelSamples[out.levelHistCount - 1 - i];
  }

  int look = (out.levelHistCount >= 8) ? 8 : out.levelHistCount;
  float d = out.levelHist[out.levelHistCount - 1] - out.levelHist[out.levelHistCount - look];
  if (d > 0.03f)
    out.trend = 1;
  else if (d < -0.03f)
    out.trend = -1;
  else
    out.trend = 0;

  strncpy(out.lastDataTime, latestTime.c_str(), sizeof(out.lastDataTime) - 1);
  out.lastDataTime[sizeof(out.lastDataTime) - 1] = '\0';
  strncpy(out.source, "ANA TelemetriaWS", sizeof(out.source) - 1);
  out.source[sizeof(out.source) - 1] = '\0';
  out.valid = true;
  out.lastSuccessMs = millis();
  out.lastError[0] = '\0';
  return true;
}

bool SingrehFetcher::fetch(dashboard::SingrehData &out, String &errOut, bool strictSelect) {
  if (preferredIndex_ < 0 || preferredIndex_ >= kStationCount_) preferredIndex_ = 0;

  if (strictSelect) {
    int i = preferredIndex_;
    dashboard::SingrehData candidate = {};
    String e;
    fetchStationMeta(kStationsGo_[i], candidate, e);
    if (fetchSeriesForStation(kStationsGo_[i], candidate, e)) {
      out = candidate;
      return true;
    }

    candidate.valid = false;
    candidate.lastSuccessMs = 0;
    if (candidate.stationCode[0] == '\0') {
      strncpy(candidate.stationCode, kStationsGo_[i], sizeof(candidate.stationCode) - 1);
      strncpy(candidate.stationName, "Estacao sem dado", sizeof(candidate.stationName) - 1);
      strncpy(candidate.stationCityUf, "GO", sizeof(candidate.stationCityUf) - 1);
    }
    candidate.stationCode[sizeof(candidate.stationCode) - 1] = '\0';
    candidate.stationName[sizeof(candidate.stationName) - 1] = '\0';
    candidate.stationCityUf[sizeof(candidate.stationCityUf) - 1] = '\0';
    strncpy(candidate.source, "ANA TelemetriaWS", sizeof(candidate.source) - 1);
    candidate.source[sizeof(candidate.source) - 1] = '\0';
    strncpy(candidate.lastError, e.c_str(), sizeof(candidate.lastError) - 1);
    candidate.lastError[sizeof(candidate.lastError) - 1] = '\0';
    out = candidate;
    return true;
  }

  for (int k = 0; k < kStationCount_; ++k) {
    int i = (preferredIndex_ + k) % kStationCount_;
    dashboard::SingrehData candidate = {};
    String e;
    if (!fetchStationMeta(kStationsGo_[i], candidate, e)) continue;
    if (!fetchSeriesForStation(kStationsGo_[i], candidate, e)) continue;
    out = candidate;
    preferredIndex_ = i;
    return true;
  }

  errOut = "SINGREH: nenhuma estacao GO com dados";
  return false;
}

}  // namespace dashboard::domain

