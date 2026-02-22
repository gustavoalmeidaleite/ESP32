#include "dashboard/domain/ReservatoriosFetcher.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

namespace dashboard::domain {

static const char *kResIds[] = {
    "TOSMES",  // Serra da Mesa
    "PRITUM",  // Itumbiara
    "PRSSIM",  // Sao Simao
    "PNUCB4",  // Corumba-4
    "PNUCB3",  // Corumba-3
    "COCORU",  // Corumba
    "PNUSBL",  // Batalha
    "PRCDOU"   // C. Dourada
};
static const char *kResNames[] = {"SERRA MESA", "ITUMBIARA", "SAO SIMAO", "CORUMBA 4",
                                  "CORUMBA 3", "CORUMBA", "BATALHA", "C. DOURADA"};
static constexpr int kResTargetCount = (int)(sizeof(kResIds) / sizeof(kResIds[0]));

static int findReservIndexById(const char *id) {
  for (int i = 0; i < kResTargetCount; ++i) {
    if (strcmp(kResIds[i], id) == 0) return i;
  }
  return -1;
}

static void trendPush(dashboard::TrendBuffer &tb, float v) {
  if (isnan(v)) return;
  if (tb.count < 16) {
    tb.points[tb.count++] = v;
    return;
  }
  for (int i = 1; i < 16; ++i) tb.points[i - 1] = tb.points[i];
  tb.points[15] = v;
}

static void updateReservatorioTrend(dashboard::ReservatorioItem &it) {
  if (it.trendBuf.count < 2) {
    it.trend = 0;
    it.delta = 0.0f;
    return;
  }
  int n = it.trendBuf.count;
  int look = (n >= 5) ? 5 : n;
  float oldV = it.trendBuf.points[n - look];
  float newV = it.trendBuf.points[n - 1];
  it.delta = newV - oldV;
  if (it.delta > 0.2f)
    it.trend = 1;
  else if (it.delta < -0.2f)
    it.trend = -1;
  else
    it.trend = 0;
}

static bool parseReservatoriosPayloadLine(char *line, dashboard::ReservatorioItem *items, int itemCount) {
  // CSV fields we need:
  // 5=id_reservatorio, 6=nom_reservatorio, 8=din_instante, 9=nivel, 11=volumeUtil
  char *fields[32];
  int nf = 0;
  char *tok = strtok(line, ";");
  while (tok && nf < 32) {
    fields[nf++] = tok;
    tok = strtok(nullptr, ";");
  }
  if (nf < 12) return false;
  int idx = findReservIndexById(fields[5]);
  if (idx < 0 || idx >= itemCount) return false;

  dashboard::ReservatorioItem &it = items[idx];
  it.valid = true;
  strncpy(it.id, fields[5], sizeof(it.id) - 1);
  it.id[sizeof(it.id) - 1] = '\0';
  if (fields[6] && fields[6][0]) {
    strncpy(it.nome, fields[6], sizeof(it.nome) - 1);
    it.nome[sizeof(it.nome) - 1] = '\0';
  }
  if (fields[8] && strlen(fields[8]) >= 10) {
    strncpy(it.lastDate, fields[8], 10);
    it.lastDate[10] = '\0';
  }
  float nivel = String(fields[9]).toFloat();
  float vol = String(fields[11]).toFloat();
  if (vol > 0.0f) {
    it.volumeUtilPct = vol;
    strcpy(it.metricLabel, "Vol util");
    trendPush(it.trendBuf, vol);
    if (vol >= 60.0f) {
      strcpy(it.supplyStatus, "OK");
      strcpy(it.supplyNote, "situacao regular");
    } else if (vol >= 30.0f) {
      strcpy(it.supplyStatus, "ATENCAO");
      strcpy(it.supplyNote, "monitorar volume util");
    } else {
      strcpy(it.supplyStatus, "CRITICO");
      strcpy(it.supplyNote, "baixo volume util");
    }
  } else {
    it.nivelM = nivel;
    strcpy(it.metricLabel, "Nivel");
    trendPush(it.trendBuf, nivel);
    strcpy(it.supplyStatus, "SEM PUBLICO");
    strcpy(it.supplyNote, "sem status publico");
  }
  strncpy(it.source, "ONS", sizeof(it.source) - 1);
  it.source[sizeof(it.source) - 1] = '\0';
  it.lastSuccessMs = millis();
  updateReservatorioTrend(it);
  return true;
}

bool ReservatoriosFetcher::fetch(String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "RES: sem WiFi";
    store_.recordFailure(dashboard::FAIL_WIFI, "RES sem WiFi");
    return false;
  }

  auto tryFetchYear = [&](int year, dashboard::ReservatorioItem *tmp, String &localErr) -> bool {
    String url =
        "https://ons-aws-prod-opendata.s3.amazonaws.com/dataset/dados_hidrologicos_di/"
        "DADOS_HIDROLOGICOS_RES_" +
        String(year) + ".csv";

    uint32_t t0 = millis();
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    if (!http.begin(client, url)) {
      localErr = "RES begin";
      store_.recordApiResult(dashboard::API_ONS, -1, millis() - t0, false, localErr);
      store_.recordFailure(dashboard::FAIL_DNS, "RES begin");
      return false;
    }
    http.setUserAgent("ESP32-Reservatorios/1.0");
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(15000);
    int code = http.GET();
    if (code != 200) {
      localErr = "RES HTTP " + String(code) + " y" + String(year);
      store_.recordApiResult(dashboard::API_ONS, code, millis() - t0, false, localErr);
      store_.recordFailure(code == -11 ? dashboard::FAIL_TIMEOUT : dashboard::FAIL_HTTP, localErr);
      http.end();
      return false;
    }

    WiFiClient *stream = http.getStreamPtr();
    String line;
    bool firstLine = true;
    while (http.connected() && (stream->available() || stream->connected())) {
      line = stream->readStringUntil('\n');
      if (line.length() == 0) continue;
      line.trim();
      if (line.length() == 0) continue;
      if (firstLine) {
        firstLine = false;
        continue;  // header
      }
      if (line.length() > 510) continue;
      char buf[512];
      line.toCharArray(buf, sizeof(buf));
      parseReservatoriosPayloadLine(buf, tmp, kResTargetCount);
    }
    http.end();
    store_.recordApiResult(dashboard::API_ONS, 200, millis() - t0, true, "");
    return true;
  };

  dashboard::ReservatorioItem tmp[kResTargetCount] = {};
  for (int i = 0; i < kResTargetCount; ++i) {
    strncpy(tmp[i].id, kResIds[i], sizeof(tmp[i].id) - 1);
    strncpy(tmp[i].nome, kResNames[i], sizeof(tmp[i].nome) - 1);
    strcpy(tmp[i].metricLabel, "Vol util");
    strcpy(tmp[i].source, "ONS");
    strcpy(tmp[i].supplyStatus, "SEM PUBLICO");
    strcpy(tmp[i].supplyNote, "sem status publico");
  }

  struct tm ti;
  int year = 2026;
  if (getLocalTime(&ti, 20)) year = ti.tm_year + 1900;
  String tryErr1, tryErr2;
  bool got = tryFetchYear(year, tmp, tryErr1);
  if (!got) got = tryFetchYear(year - 1, tmp, tryErr2);
  if (!got) {
    errOut = tryErr2.length() ? tryErr2 : tryErr1;
    return false;
  }

  bool anyValid = false;
  for (int i = 0; i < kResTargetCount; ++i) {
    if (tmp[i].valid) {
      anyValid = true;
      break;
    }
  }
  if (!anyValid) {
    errOut = "RES sem dados";
    store_.recordFailure(dashboard::FAIL_PARSE, errOut);
    return false;
  }

  store_.setReservatorios(tmp, kResTargetCount, millis(), "");
  return true;
}

}  // namespace dashboard::domain

