#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

TFT_eSPI tft;
Preferences prefs;

// --- Hardware pins (touch is bit-banged XPT2046 on these boards) ---
static const int PIN_TFT_BL = 21;
static const int PIN_TOUCH_CS = 33;
static const int PIN_SD_CS = 5;
static const int PIN_TOUCH_SCLK = 25;
static const int PIN_TOUCH_MISO = 39;
static const int PIN_TOUCH_MOSI = 32;
static const int PIN_TOUCH_IRQ = 36;

// --- Network ---
static const char *WIFI_SSID = "VIVOFIBRA-WIFI6-C691";
static const char *WIFI_PASS = "k3JFLsW9yWXbMNW";

// --- Timing ---
static const uint32_t FETCH_INTERVAL_MS = 10000;
static const uint32_t HISTORY_FETCH_INTERVAL_MS = 300000;
static const uint32_t WIFI_RETRY_INTERVAL_MS = 10000;
static const uint32_t UI_REFRESH_MS = 500;
static const uint32_t WEATHER_FETCH_INTERVAL_MS = 900000;  // 15 min
static const uint32_t WEATHER_RETRY_FAIL_MS = 20000;       // 20 s on error
static const uint32_t TIME_SYNC_RETRY_MS = 60000;

// --- Theme: Matrix ---
static const uint16_t COLOR_BG = TFT_BLACK;
static const uint16_t COLOR_CARD = TFT_BLACK;
static const uint16_t COLOR_CARD_HERO = TFT_BLACK;
static const uint16_t COLOR_TEXT = 0x07E0;                // green
static const uint16_t COLOR_TEXT_DIM = 0x07E0;            // force same green
static const uint16_t COLOR_BORDER = 0x07E0;              // force same green
static const uint16_t COLOR_WEATHER_TEXT = COLOR_TEXT;
static const uint16_t COLOR_WEATHER_DIM = COLOR_TEXT_DIM;
static const uint16_t COLOR_WEATHER_BORDER = COLOR_BORDER;

enum ScreenMode { SCREEN_MENU = 0, SCREEN_FINANCE = 1, SCREEN_CHART = 2, SCREEN_WEATHER = 3 };
enum ChartAsset {
  CHART_BTC_USD = 0,
  CHART_BTC_BRL,
  CHART_USD_BRL,
  CHART_IBOV,
  CHART_SP500,
  CHART_VIX,
  CHART_GOLD,
  CHART_COUNT
};

struct Rect {
  int x;
  int y;
  int w;
  int h;
};

struct MarketData {
  float btcUsd;
  float btcBrl;
  float usdBrl;
  float ibov;
  float sp500;
  float vix;
  float gold;
  uint32_t lastSuccessMs;
};

struct WeatherData {
  bool valid;
  float tempC;
  float feelsC;
  float humidity;
  float windKmh;
  float windDirDeg;
  float pressureHpa;
  float precipMm;
  float rainProbPct;
  float uv;
  char condition[24];
  char sunrise[6];
  char sunset[6];
  char moonPhase[16];
  int moonIllumPct;
  float hourTemp[4];
  float hourRain[4];
  char hourLabel[4][6];
  uint32_t lastSuccessMs;
  char lastError[64];
};

static ScreenMode currentScreen = SCREEN_MENU;
static ChartAsset currentChartAsset = CHART_BTC_USD;

static MarketData gData = {NAN, NAN, NAN, NAN, NAN, NAN, NAN, 0};
static float gSeries[CHART_COUNT][24];
static int gSeriesCount[CHART_COUNT];
static String gStatus = "Inicializando";
static WeatherData gWeather = {};

static portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t gDataTaskHandle = nullptr;
static bool gTimeSynced = false;
static uint32_t gLastTimeSyncTryMs = 0;

// touch state
static bool touchWasDown = false;
static bool touchTapCandidate = false;
static bool touchActionLocked = false;
static uint16_t touchStartX = 0;
static uint16_t touchStartY = 0;
static uint32_t touchStartMs = 0;
static uint32_t lastTouchEventMs = 0;
static ScreenMode touchStartScreen = SCREEN_MENU;

// ui state/cache
static bool menuDrawn = false;
static bool financeLayoutDrawn = false;
static bool weatherLayoutDrawn = false;
static uint32_t lastUiRenderMs = 0;
static int lastHeaderWifiState = -1;
static bool financeCacheValid = false;
static String lastCardValue[CHART_COUNT];
static String lastCardLow[CHART_COUNT];
static String lastCardHigh[CHART_COUNT];
static int lastClockSecond = -1;
static String lastWeatherFooter = "";
static String lastWeatherClock = "";
static String lastWeatherHeroTemp = "";
static String lastWeatherHeroCond = "";
static String lastWeatherHeroFeels = "";
static String lastWeatherMetric[6];
static String lastWeatherLine1 = "";
static String lastWeatherLine2 = "";
static int lastWeatherIconCode = -1;

// touch calibration persisted
static const ChartAsset CALIBRATION_ORDER[CHART_COUNT] = {
    CHART_BTC_USD, CHART_BTC_BRL, CHART_USD_BRL, CHART_IBOV,
    CHART_SP500, CHART_VIX, CHART_GOLD};
static const int TOUCH_HIT_RADIUS_PX = 44;
static int calibrationIndex = 0;
static int calTouchX[CHART_COUNT];
static int calTouchY[CHART_COUNT];

// Menu/UI calibration: MENU + cards 2..7 (card 1 removido da tela inicial)
static const int MENU_TOUCH_COUNT = 7;
static int menuTouchX[MENU_TOUCH_COUNT];
static int menuTouchY[MENU_TOUCH_COUNT];
static bool menuCalActive = false;
static int menuCalIndex = 0;

static int menuCalSlotToCardIndex(int slot) {
  if (slot <= 0) return 0;  // MENU
  return slot + 1;          // slots 1..6 -> cards 2..7
}

// Forward declarations (used by helpers defined before network section).
static bool httpGet(const String &url, String &payload, String &errOut);
static bool httpGetPlain(const String &url, String &payload, String &errOut);
static bool fetchWttrPayload(String &payload, String &errOut);

// -------- utils --------
static bool pointInRect(int x, int y, const Rect &r) {
  return (x >= r.x && x <= (r.x + r.w) && y >= r.y && y <= (r.y + r.h));
}

static String fmt2(float v) { return isnan(v) ? "--" : String(v, 2); }
static String fmt1(float v) { return isnan(v) ? "--" : String(v, 1); }
static String fmt4(float v) { return isnan(v) ? "--" : String(v, 4); }
static String fmt0(float v) { return isnan(v) ? "--" : String(v, 0); }

static const char *assetShort(ChartAsset a) {
  switch (a) {
    case CHART_BTC_USD:
      return "BTC/USD";
    case CHART_BTC_BRL:
      return "BTC/BRL";
    case CHART_USD_BRL:
      return "USD/BRL";
    case CHART_IBOV:
      return "IBOV";
    case CHART_SP500:
      return "S&P 500";
    case CHART_VIX:
      return "VIX";
    case CHART_GOLD:
      return "OURO";
    default:
      return "?";
  }
}

static const char *assetChartTitle(ChartAsset a) {
  switch (a) {
    case CHART_BTC_USD:
      return "BTC/USD - 24h";
    case CHART_BTC_BRL:
      return "BTC/BRL - 24h";
    case CHART_USD_BRL:
      return "USD/BRL - 24h";
    case CHART_IBOV:
      return "IBOV - 24h";
    case CHART_SP500:
      return "S&P 500 - 24h";
    case CHART_VIX:
      return "VIX - 24h";
    case CHART_GOLD:
      return "OURO - 24h";
    default:
      return "Grafico - 24h";
  }
}

static MarketData readDataSnapshot() {
  MarketData snap;
  portENTER_CRITICAL(&gMux);
  snap = gData;
  portEXIT_CRITICAL(&gMux);
  return snap;
}

static WeatherData readWeatherSnapshot() {
  WeatherData snap;
  portENTER_CRITICAL(&gMux);
  snap = gWeather;
  portEXIT_CRITICAL(&gMux);
  return snap;
}

static const char *weekdayPt(int wday) {
  static const char *names[] = {"Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sab"};
  if (wday < 0 || wday > 6) return "---";
  return names[wday];
}

static bool isClockValid() {
  // Evita calculo astronômico com relógio não sincronizado (epoch inválido).
  return time(nullptr) > 1704067200;  // 2024-01-01 UTC
}

static void trimHour(const char *isoDateTime, char out[6]) {
  // "2026-02-20T14:00" -> "14:00"
  if (!isoDateTime || strlen(isoDateTime) < 16) {
    strcpy(out, "--:--");
    return;
  }
  out[0] = isoDateTime[11];
  out[1] = isoDateTime[12];
  out[2] = ':';
  out[3] = isoDateTime[14];
  out[4] = isoDateTime[15];
  out[5] = '\0';
}

static void parseAmPmTo24(const char *in, char out[6]) {
  // Ex.: "6:05 AM" -> "06:05"
  if (!in || strlen(in) < 4) {
    strcpy(out, "--:--");
    return;
  }
  int h = 0, m = 0;
  char ap[3] = {0};
  if (sscanf(in, "%d:%d %2s", &h, &m, ap) != 3) {
    strcpy(out, "--:--");
    return;
  }
  bool pm = (ap[0] == 'P' || ap[0] == 'p');
  if (pm && h < 12) h += 12;
  if (!pm && h == 12) h = 0;
  snprintf(out, 6, "%02d:%02d", h, m);
}

static const char *weatherCodePt(int code) {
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

static void calcMoonPhaseNow(time_t nowLocal, char outPhase[16], int &outIllumPct) {
  // Aproximacao astronomica para uso em UI embarcada.
  const double synodic = 29.53058867;
  double jd = 2440587.5 + ((double)nowLocal / 86400.0);
  double days = jd - 2451550.1;
  double age = fmod(days, synodic);
  if (age < 0) age += synodic;
  double illum = 0.5 * (1.0 - cos((2.0 * PI * age) / synodic));
  outIllumPct = (int)round(illum * 100.0);

  if (age < 1.84566) {
    strcpy(outPhase, "Lua nova");
  } else if (age < 5.53699) {
    strcpy(outPhase, "Crescente");
  } else if (age < 9.22831) {
    strcpy(outPhase, "Quarto cres.");
  } else if (age < 12.91963) {
    strcpy(outPhase, "Gibosa cres.");
  } else if (age < 16.61096) {
    strcpy(outPhase, "Lua cheia");
  } else if (age < 20.30228) {
    strcpy(outPhase, "Gibosa mingu.");
  } else if (age < 23.99361) {
    strcpy(outPhase, "Quarto mingu.");
  } else if (age < 27.68493) {
    strcpy(outPhase, "Minguante");
  } else {
    strcpy(outPhase, "Lua nova");
  }
}

static bool fetchMoonWttr(char outPhase[16], int &outIllumPct, String &errOut) {
  String payload;
  if (!fetchWttrPayload(payload, errOut)) {
    errOut = "MOON: " + errOut;
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "MOON parse";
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

static const char *windDirectionPt(float deg) {
  if (isnan(deg)) return "--";
  static const char *dirs[] = {"N",  "NE", "L",  "SE", "S", "SO", "O", "NO"};
  int idx = (int)round(deg / 45.0f) % 8;
  if (idx < 0) idx += 8;
  return dirs[idx];
}

static bool getSeriesMinMax(ChartAsset asset, float &outMin, float &outMax) {
  portENTER_CRITICAL(&gMux);
  int n = gSeriesCount[(int)asset];
  if (n < 2) {
    portEXIT_CRITICAL(&gMux);
    return false;
  }
  float minV = 1e12f;
  float maxV = -1e12f;
  for (int i = 0; i < n; ++i) {
    float v = gSeries[(int)asset][i];
    if (isnan(v)) continue;
    if (v < minV) minV = v;
    if (v > maxV) maxV = v;
  }
  portEXIT_CRITICAL(&gMux);
  if (minV > maxV) return false;
  outMin = minV;
  outMax = maxV;
  return true;
}

static String fmtMinMax(ChartAsset a, float v) {
  if (isnan(v)) return "--";
  switch (a) {
    case CHART_BTC_USD:
    case CHART_BTC_BRL:
    case CHART_IBOV:
      return String(v, 0);
    case CHART_USD_BRL:
      return String(v, 4);
    case CHART_SP500:
    case CHART_GOLD:
      return String(v, 1);
    case CHART_VIX:
      return String(v, 2);
    default:
      return String(v, 2);
  }
}

static void minMaxText(ChartAsset a, String &low, String &high) {
  float lo = NAN, hi = NAN;
  if (!getSeriesMinMax(a, lo, hi)) {
    low = "L:--";
    high = "H:--";
    return;
  }
  low = "L:" + fmtMinMax(a, lo);
  high = "H:" + fmtMinMax(a, hi);
}

// -------- calibration persistence --------
static void saveCalibrationToNvs() {
  prefs.begin("touchcal", false);
  prefs.putBool("valid", true);
  for (int i = 0; i < CHART_COUNT; ++i) {
    String kx = "x" + String(i);
    String ky = "y" + String(i);
    prefs.putInt(kx.c_str(), calTouchX[i]);
    prefs.putInt(ky.c_str(), calTouchY[i]);
  }
  prefs.putBool("menu_valid", true);
  for (int i = 0; i < MENU_TOUCH_COUNT; ++i) {
    String kx = "mx" + String(i);
    String ky = "my" + String(i);
    prefs.putInt(kx.c_str(), menuTouchX[i]);
    prefs.putInt(ky.c_str(), menuTouchY[i]);
  }
  prefs.end();
}

static bool loadCalibrationFromNvs() {
  prefs.begin("touchcal", true);
  bool valid = prefs.getBool("valid", false);
  if (!valid) {
    prefs.end();
    return false;
  }
  for (int i = 0; i < CHART_COUNT; ++i) {
    String kx = "x" + String(i);
    String ky = "y" + String(i);
    int x = prefs.getInt(kx.c_str(), -1);
    int y = prefs.getInt(ky.c_str(), -1);
    if (x < 0 || y < 0) {
      prefs.end();
      return false;
    }
    calTouchX[i] = x;
    calTouchY[i] = y;
  }
  bool menuValid = prefs.getBool("menu_valid", false);
  if (menuValid) {
    for (int i = 0; i < MENU_TOUCH_COUNT; ++i) {
      String kx = "mx" + String(i);
      String ky = "my" + String(i);
      int x = prefs.getInt(kx.c_str(), -1);
      int y = prefs.getInt(ky.c_str(), -1);
      if (x < 0 || y < 0) {
        menuValid = false;
        break;
      }
      menuTouchX[i] = x;
      menuTouchY[i] = y;
    }
  }
  prefs.end();
  // If menu calibration missing, keep defaults (filled later in setup).
  return true;
}

static bool isNearTouchPoint(int x, int y, int cx, int cy, int radiusPx = TOUCH_HIT_RADIUS_PX) {
  if (cx < 0 || cy < 0) return false;
  int dx = x - cx;
  int dy = y - cy;
  return (dx * dx + dy * dy) <= (radiusPx * radiusPx);
}

static bool findTouchedAssetByCalibration(int x, int y, ChartAsset &outAsset) {
  long bestD2 = 0x7fffffff;
  bool found = false;
  for (int i = 0; i < CHART_COUNT; ++i) {
    if (calTouchX[i] < 0 || calTouchY[i] < 0) continue;
    int dx = x - calTouchX[i];
    int dy = y - calTouchY[i];
    long d2 = (long)dx * dx + (long)dy * dy;
    long lim = (long)TOUCH_HIT_RADIUS_PX * TOUCH_HIT_RADIUS_PX;
    if (d2 <= lim && d2 < bestD2) {
      bestD2 = d2;
      outAsset = (ChartAsset)i;
      found = true;
    }
  }
  return found;
}

// -------- network --------
static void connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  static uint32_t lastTry = 0;
  uint32_t now = millis();
  if (now - lastTry < WIFI_RETRY_INTERVAL_MS) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  lastTry = now;
}

static void ensureTimeSynced() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (gTimeSynced) return;
  uint32_t nowMs = millis();
  if (nowMs - gLastTimeSyncTryMs < TIME_SYNC_RETRY_MS) return;
  gLastTimeSyncTryMs = nowMs;

  configTzTime("BRT3", "pool.ntp.org", "time.nist.gov");
  struct tm ti;
  if (getLocalTime(&ti, 3000)) gTimeSynced = true;
}

static bool httpGet(const String &url, String &payload, String &errOut) {
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  if (!http.begin(client, url)) {
    errOut = "HTTP begin falhou";
    return false;
  }

  http.setUserAgent("ESP32-TFT-Market/solid-1.0");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(5000);
  http.addHeader("Accept", "application/json");

  int code = http.GET();
  if (code != 200) {
    errOut = "HTTP " + String(code);
    http.end();
    return false;
  }

  payload = http.getString();
  http.end();
  return true;
}

static bool httpGetPlain(const String &url, String &payload, String &errOut) {
  HTTPClient http;
  if (!http.begin(url)) {
    errOut = "HTTP begin falhou";
    return false;
  }

  http.setUserAgent("ESP32-TFT-Market/solid-1.0");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(5000);
  http.addHeader("Accept", "application/json");

  int code = http.GET();
  if (code != 200) {
    errOut = "HTTP " + String(code);
    http.end();
    return false;
  }

  payload = http.getString();
  http.end();
  return true;
}

static bool fetchWttrPayload(String &payload, String &errOut) {
  String e1, e2, e3;
  if (!httpGet("https://wttr.in/Goiania?format=j1", payload, e1)) {
    if (!httpGet("https://wttr.in/Goi%C3%A2nia?format=j1", payload, e2)) {
      if (!httpGetPlain("http://wttr.in/Goiania?format=j1", payload, e3)) {
        errOut = "WTTR: " + e1 + " | " + e2 + " | " + e3;
        return false;
      }
    }
  }
  return true;
}

static bool fetchYahooSpark(const String &symbols, const String &range, const String &interval,
                            String &payload, String &errOut) {
  String ts = String(millis() / 1000);
  String q1 = "https://query1.finance.yahoo.com/v7/finance/spark?symbols=" + symbols +
              "&range=" + range + "&interval=" + interval + "&t=" + ts;
  if (httpGet(q1, payload, errOut)) return true;

  String err1 = errOut;
  String q2 = "https://query2.finance.yahoo.com/v7/finance/spark?symbols=" + symbols +
              "&range=" + range + "&interval=" + interval + "&t=" + ts;
  if (httpGet(q2, payload, errOut)) return true;

  errOut = "YF q1:" + err1 + " | q2:" + errOut;
  return false;
}

static bool fetchFxAndBtc(float &outUsdBrl, float &outBtcUsd, String &errOut) {
  {
    String payload;
    if (!httpGet("https://economia.awesomeapi.com.br/json/last/USD-BRL", payload, errOut)) {
      errOut = "FX: " + errOut;
      return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, payload)) {
      errOut = "FX parse";
      return false;
    }
    const char *bid = doc["USDBRL"]["bid"] | "";
    outUsdBrl = String(bid).toFloat();
    if (outUsdBrl <= 0.0f) {
      errOut = "FX invalido";
      return false;
    }
  }

  {
    String payload;
    if (!httpGet("https://api.binance.com/api/v3/ticker/price?symbol=BTCUSDT", payload, errOut)) {
      errOut = "BTC: " + errOut;
      return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, payload)) {
      errOut = "BTC parse";
      return false;
    }
    const char *px = doc["price"] | "";
    outBtcUsd = String(px).toFloat();
    if (outBtcUsd <= 0.0f) {
      errOut = "BTC invalido";
      return false;
    }
  }

  return true;
}

static bool fetchIndices(float &outIbov, float &outSp500, float &outVix, float &outGold,
                         String &errOut) {
  String payload;
  if (!fetchYahooSpark("%5EBVSP,%5EGSPC,%5EVIX,GC%3DF", "1d", "1m", payload, errOut)) {
    errOut = "IDX: " + errOut;
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "IDX parse";
    return false;
  }

  outIbov = NAN;
  outSp500 = NAN;
  outVix = NAN;
  outGold = NAN;

  JsonArray result = doc["spark"]["result"].as<JsonArray>();
  for (JsonObject item : result) {
    const char *sym = item["symbol"] | "";
    float p = item["response"][0]["meta"]["regularMarketPrice"] | NAN;
    if (strcmp(sym, "^BVSP") == 0) outIbov = p;
    if (strcmp(sym, "^GSPC") == 0) outSp500 = p;
    if (strcmp(sym, "^VIX") == 0) outVix = p;
    if (strcmp(sym, "GC=F") == 0) outGold = p;
  }

  if (isnan(outIbov) || isnan(outSp500) || isnan(outVix) || isnan(outGold)) {
    errOut = "IDX incompleto";
    return false;
  }
  return true;
}

static bool fetchWeatherGoiania(WeatherData &out, String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "WEA: sem WiFi";
    return false;
  }
  String payload;
  String urlHttps =
      "https://api.open-meteo.com/v1/forecast?latitude=-16.6869&longitude=-49.2648"
      "&current=temperature_2m,apparent_temperature,relative_humidity_2m,precipitation,"
      "rain,weather_code,surface_pressure,wind_speed_10m,wind_direction_10m,uv_index"
      "&hourly=temperature_2m,precipitation_probability&daily=sunrise,sunset"
      "&timezone=America%2FSao_Paulo&forecast_days=3";
  String urlHttp = urlHttps;
  urlHttp.replace("https://", "http://");

  // Tenta HTTPS com retry curto. Se falhar (ex.: TLS/SNI), cai para HTTP.
  String e1, e2;
  if (!httpGet(urlHttps, payload, e1)) {
    delay(120);
    if (!httpGet(urlHttps, payload, e2)) {
      String e3;
      if (!httpGetPlain(urlHttp, payload, e3)) {
        errOut = "WEA: " + e1 + " | " + e2 + " | " + e3;
        return false;
      }
    }
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "WEA parse";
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
      trimHour(ts, out.hourLabel[k]);
      out.hourTemp[k] = temps[idx] | NAN;
      out.hourRain[k] = rainP[idx] | NAN;
    }
  }

  // chuva atual/proxima janela
  out.rainProbPct = out.hourRain[0];
  if (isnan(out.rainProbPct)) out.rainProbPct = 0.0f;

  JsonArray sunrise = doc["daily"]["sunrise"].as<JsonArray>();
  JsonArray sunset = doc["daily"]["sunset"].as<JsonArray>();
  if (sunrise.size() > 0) {
    const char *sr = sunrise[0] | "";
    trimHour(sr, out.sunrise);
  } else {
    strcpy(out.sunrise, "--:--");
  }
  if (sunset.size() > 0) {
    const char *ss = sunset[0] | "";
    trimHour(ss, out.sunset);
  } else {
    strcpy(out.sunset, "--:--");
  }

  if (isClockValid()) {
    time_t nowLocal = time(nullptr);
    calcMoonPhaseNow(nowLocal, out.moonPhase, out.moonIllumPct);
  } else {
    strcpy(out.moonPhase, "--");
    out.moonIllumPct = -1;
  }
  out.lastSuccessMs = millis();
  out.lastError[0] = '\0';
  return true;
}

static bool fetchWeatherWttrGoiania(WeatherData &out, String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "WTTR: sem WiFi";
    return false;
  }
  String payload;
  if (!fetchWttrPayload(payload, errOut)) return false;

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "WTTR parse";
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

  JsonObject astro = day0["astronomy"][0];
  parseAmPmTo24(astro["sunrise"] | "", out.sunrise);
  parseAmPmTo24(astro["sunset"] | "", out.sunset);
  const char *mp = astro["moon_phase"] | "";
  strncpy(out.moonPhase, mp, sizeof(out.moonPhase) - 1);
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

  if ((out.moonPhase[0] == '\0' || out.moonIllumPct <= 0) && isClockValid()) {
    time_t nowLocal = time(nullptr);
    calcMoonPhaseNow(nowLocal, out.moonPhase, out.moonIllumPct);
  } else if (out.moonPhase[0] == '\0' || out.moonIllumPct <= 0) {
    strcpy(out.moonPhase, "--");
    out.moonIllumPct = -1;
  }

  out.lastSuccessMs = millis();
  out.lastError[0] = '\0';
  return true;
}

static bool fetchBtc24hSeries(const char *symbol, float *outArr, int &outCount, String &errOut) {
  String payload;
  String url =
      "https://api.binance.com/api/v3/klines?symbol=" + String(symbol) + "&interval=1h&limit=24";
  if (!httpGet(url, payload, errOut)) {
    errOut = String(symbol) + ": " + errOut;
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = String(symbol) + ": parse";
    return false;
  }

  JsonArray arr = doc.as<JsonArray>();
  int n = 0;
  for (JsonVariant v : arr) {
    if (!v.is<JsonArray>()) continue;
    const char *closePx = v[4] | "";
    float px = String(closePx).toFloat();
    if (px > 0.0f && n < 24) outArr[n++] = px;
  }

  if (n < 2) {
    errOut = String(symbol) + ": sem serie";
    return false;
  }
  outCount = n;
  return true;
}

static bool parseSparkSeries(const String &payload, const char *symbol, float *outArr, int &outCount) {
  JsonDocument doc;
  if (deserializeJson(doc, payload)) return false;

  JsonArray result = doc["spark"]["result"].as<JsonArray>();
  for (JsonObject item : result) {
    const char *sym = item["symbol"] | "";
    if (strcmp(sym, symbol) != 0) continue;
    JsonArray close = item["response"][0]["indicators"]["quote"][0]["close"].as<JsonArray>();
    int n = 0;
    for (JsonVariant v : close) {
      float p = v | NAN;
      if (!isnan(p) && p > 0.0f && n < 24) outArr[n++] = p;
    }
    outCount = n;
    return n >= 2;
  }
  return false;
}

static bool fetchMarketData() {
  connectWifi();
  if (WiFi.status() != WL_CONNECTED) return false;

  String err;
  bool any = false;

  float fUsdBrl = NAN, fBtcUsd = NAN;
  if (fetchFxAndBtc(fUsdBrl, fBtcUsd, err)) {
    portENTER_CRITICAL(&gMux);
    gData.usdBrl = fUsdBrl;
    gData.btcUsd = fBtcUsd;
    if (!isnan(gData.usdBrl) && !isnan(gData.btcUsd)) gData.btcBrl = gData.btcUsd * gData.usdBrl;
    portEXIT_CRITICAL(&gMux);
    any = true;
  }

  float fIbov = NAN, fSp500 = NAN, fVix = NAN, fGold = NAN;
  if (fetchIndices(fIbov, fSp500, fVix, fGold, err)) {
    portENTER_CRITICAL(&gMux);
    gData.ibov = fIbov;
    gData.sp500 = fSp500;
    gData.vix = fVix;
    gData.gold = fGold;
    portEXIT_CRITICAL(&gMux);
    any = true;
  }

  if (any) {
    portENTER_CRITICAL(&gMux);
    gData.lastSuccessMs = millis();
    portEXIT_CRITICAL(&gMux);
    gStatus = "Atualizado";
    return true;
  }

  gStatus = err.length() ? err : "Sem dados";
  return false;
}

static void refresh24hSeries() {
  connectWifi();
  if (WiFi.status() != WL_CONNECTED) return;

  String err;
  int n = 0;
  float tmp[24];

  if (fetchBtc24hSeries("BTCUSDT", tmp, n, err)) {
    portENTER_CRITICAL(&gMux);
    for (int i = 0; i < n; ++i) gSeries[CHART_BTC_USD][i] = tmp[i];
    gSeriesCount[CHART_BTC_USD] = n;
    portEXIT_CRITICAL(&gMux);
  }

  if (fetchBtc24hSeries("BTCBRL", tmp, n, err)) {
    portENTER_CRITICAL(&gMux);
    for (int i = 0; i < n; ++i) gSeries[CHART_BTC_BRL][i] = tmp[i];
    gSeriesCount[CHART_BTC_BRL] = n;
    portEXIT_CRITICAL(&gMux);
  }

  String payload;
  if (!fetchYahooSpark("BRL%3DX,%5EBVSP,%5EGSPC,%5EVIX,GC%3DF", "1d", "1h", payload, err)) return;

  if (parseSparkSeries(payload, "BRL=X", tmp, n)) {
    portENTER_CRITICAL(&gMux);
    for (int i = 0; i < n; ++i) gSeries[CHART_USD_BRL][i] = tmp[i];
    gSeriesCount[CHART_USD_BRL] = n;
    portEXIT_CRITICAL(&gMux);
  }
  if (parseSparkSeries(payload, "^BVSP", tmp, n)) {
    portENTER_CRITICAL(&gMux);
    for (int i = 0; i < n; ++i) gSeries[CHART_IBOV][i] = tmp[i];
    gSeriesCount[CHART_IBOV] = n;
    portEXIT_CRITICAL(&gMux);
  }
  if (parseSparkSeries(payload, "^GSPC", tmp, n)) {
    portENTER_CRITICAL(&gMux);
    for (int i = 0; i < n; ++i) gSeries[CHART_SP500][i] = tmp[i];
    gSeriesCount[CHART_SP500] = n;
    portEXIT_CRITICAL(&gMux);
  }
  if (parseSparkSeries(payload, "^VIX", tmp, n)) {
    portENTER_CRITICAL(&gMux);
    for (int i = 0; i < n; ++i) gSeries[CHART_VIX][i] = tmp[i];
    gSeriesCount[CHART_VIX] = n;
    portEXIT_CRITICAL(&gMux);
  }
  if (parseSparkSeries(payload, "GC=F", tmp, n)) {
    portENTER_CRITICAL(&gMux);
    for (int i = 0; i < n; ++i) gSeries[CHART_GOLD][i] = tmp[i];
    gSeriesCount[CHART_GOLD] = n;
    portEXIT_CRITICAL(&gMux);
  }
}

static void dataTask(void *param) {
  uint32_t lastFetch = millis() - FETCH_INTERVAL_MS;
  uint32_t lastHist = millis() - HISTORY_FETCH_INTERVAL_MS;
  uint32_t lastWeather = millis() - WEATHER_FETCH_INTERVAL_MS;
  uint32_t weatherBackoffMs = 3000;  // first tries happen quickly after boot

  for (;;) {
    uint32_t now = millis();
    connectWifi();
    ensureTimeSynced();

    if (now - lastFetch >= FETCH_INTERVAL_MS) {
      fetchMarketData();
      lastFetch = now;
    }
    if (now - lastHist >= HISTORY_FETCH_INTERVAL_MS) {
      refresh24hSeries();
      lastHist = now;
    }
    if (now - lastWeather >= weatherBackoffMs) {
      WeatherData next = {};
      String wErr;
      if (fetchWeatherGoiania(next, wErr) || fetchWeatherWttrGoiania(next, wErr)) {
        // Prioriza fase da lua da API (mais confiável que cálculo local).
        char moonPhase[16] = {0};
        int moonIllum = -1;
        String moonErr;
        if (fetchMoonWttr(moonPhase, moonIllum, moonErr)) {
          strncpy(next.moonPhase, moonPhase, sizeof(next.moonPhase) - 1);
          next.moonPhase[sizeof(next.moonPhase) - 1] = '\0';
          next.moonIllumPct = moonIllum;
        }
        portENTER_CRITICAL(&gMux);
        gWeather = next;
        portEXIT_CRITICAL(&gMux);
        weatherBackoffMs = WEATHER_FETCH_INTERVAL_MS;
      } else if (wErr.length()) {
        portENTER_CRITICAL(&gMux);
        strncpy(gWeather.lastError, wErr.c_str(), sizeof(gWeather.lastError) - 1);
        gWeather.lastError[sizeof(gWeather.lastError) - 1] = '\0';
        portEXIT_CRITICAL(&gMux);
        weatherBackoffMs = WEATHER_RETRY_FAIL_MS;
      }
      lastWeather = now;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// -------- drawing --------
static Rect heroCardRect() { return {8, 28, tft.width() - 16, 52}; }

static Rect gridCardRect(int col, int row) {
  int w = tft.width();
  int cardY = 86 + row * (40 + 6);
  int leftX = 8;
  int rightX = (w / 2) + 3;
  int cardW = (w - 8 - 8 - 6) / 2;
  return {(col == 0) ? leftX : rightX, cardY, cardW, 40};
}

static Rect dashboardCardRectByIndex(int idx1to7) {
  if (idx1to7 <= 1) return heroCardRect();
  int n = idx1to7 - 2;  // 0..5
  int row = n / 2;
  int col = n % 2;
  return gridCardRect(col, row);
}

static Rect menuButtonRect() { return {0, 0, 46, 24}; }

static Rect menuTargetRectByIndex(int idx0to7) {
  if (idx0to7 == 0) return menuButtonRect();
  return dashboardCardRectByIndex(idx0to7);
}

static void drawMenuScreen() {
  if (menuDrawn) return;
  tft.fillScreen(COLOR_BG);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_TEXT, COLOR_BG);
  tft.setCursor(8, 10);
  tft.print("Dashboards");

  // Area do antigo card 1 agora vira apenas titulo estatico.
  Rect titleRect = dashboardCardRectByIndex(1);
  tft.fillRoundRect(titleRect.x, titleRect.y, titleRect.w, titleRect.h, 8, COLOR_CARD);
  tft.drawRoundRect(titleRect.x, titleRect.y, titleRect.w, titleRect.h, 8, COLOR_BORDER);
  tft.setTextColor(COLOR_TEXT, COLOR_CARD);
  tft.setTextSize(2);
  int titleW = tft.textWidth("Feito com ChatGPT");
  tft.setCursor(titleRect.x + (titleRect.w - titleW) / 2, titleRect.y + (titleRect.h - 16) / 2);
  tft.print("Feito com ChatGPT");
  tft.setTextSize(1);

  for (int i = 2; i <= 7; ++i) {
    Rect r = dashboardCardRectByIndex(i);
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, COLOR_CARD);
    tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, COLOR_BORDER);
    tft.setTextColor(COLOR_TEXT, COLOR_CARD);
    if (i == 2) {
      tft.setTextSize(2);
      int w2 = tft.textWidth("Financas");
      tft.setCursor(r.x + (r.w - w2) / 2, r.y + (r.h - 16) / 2);
      tft.print("Financas");
    } else if (i == 3) {
      tft.setTextSize(2);
      int w3 = tft.textWidth("Clima");
      tft.setCursor(r.x + (r.w - w3) / 2, r.y + (r.h - 16) / 2);
      tft.print("Clima");
    } else {
      tft.setTextSize(3);
      tft.setCursor(r.x + (r.w / 2 - 6), r.y + 16);
      tft.print(i);
    }
    tft.setTextSize(1);
  }

  menuDrawn = true;
}

static void drawFinanceHeader() {
  int w = tft.width();
  tft.fillRect(0, 0, w, 24, COLOR_CARD_HERO);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_TEXT_DIM, COLOR_CARD_HERO);
  tft.setCursor(6, 8);
  tft.print("MENU");

  tft.setTextColor(COLOR_TEXT, COLOR_CARD_HERO);
  tft.setCursor(48, 8);
  if (calibrationIndex < CHART_COUNT) {
    tft.print("Calib ");
    tft.print(calibrationIndex + 1);
    tft.print("/");
    tft.print(CHART_COUNT);
    tft.print(" ");
    tft.print(assetShort(CALIBRATION_ORDER[calibrationIndex]));
  } else {
    tft.print("Finance Dashboard");
  }

  int wifi = (WiFi.status() == WL_CONNECTED) ? 1 : 0;
  tft.setCursor(w - 64, 8);
  tft.print("WiFi:");
  tft.print(wifi ? "OK" : "OFF");
  lastHeaderWifiState = wifi;
}

static void updateFinanceHeaderWifi() {
  int wifi = (WiFi.status() == WL_CONNECTED) ? 1 : 0;
  if (wifi == lastHeaderWifiState) return;
  int w = tft.width();
  tft.fillRect(w - 64, 6, 62, 14, COLOR_CARD_HERO);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_TEXT, COLOR_CARD_HERO);
  tft.setCursor(w - 64, 8);
  tft.print("WiFi:");
  tft.print(wifi ? "OK" : "OFF");
  lastHeaderWifiState = wifi;
}

static ChartAsset cardToAssetRectOrder(int col, int row) {
  if (row == 0 && col == 0) return CHART_BTC_BRL;
  if (row == 0 && col == 1) return CHART_USD_BRL;
  if (row == 1 && col == 0) return CHART_IBOV;
  if (row == 1 && col == 1) return CHART_SP500;
  if (row == 2 && col == 0) return CHART_VIX;
  return CHART_GOLD;
}

static void drawFinanceCardTemplate(const Rect &r, const char *label, bool hero) {
  uint16_t bg = hero ? COLOR_CARD_HERO : COLOR_CARD;
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, COLOR_BORDER);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_TEXT_DIM, bg);
  tft.setCursor(r.x + 8, r.y + 6);
  tft.print(label);
}

static void drawFinanceLayout() {
  if (financeLayoutDrawn) return;
  tft.fillScreen(COLOR_BG);
  drawFinanceHeader();

  drawFinanceCardTemplate(heroCardRect(), "BTC/USD", true);

  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 2; ++col) {
      Rect r = gridCardRect(col, row);
      ChartAsset a = cardToAssetRectOrder(col, row);
      drawFinanceCardTemplate(r, assetShort(a), false);
    }
  }

  financeLayoutDrawn = true;
}

static void drawCardDynamic(const Rect &r, const String &value, const String &low,
                            const String &high, bool hero) {
  uint16_t bg = hero ? COLOR_CARD_HERO : COLOR_CARD;
  tft.fillRect(r.x + 8, r.y + 20, r.w - 16, r.h - 24, bg);

  tft.setTextColor(COLOR_TEXT, bg);
  tft.setTextSize(hero ? 2 : 1);
  tft.setCursor(r.x + 8, r.y + 22);
  tft.print(value);

  tft.setTextSize(1);
  tft.setTextColor(COLOR_TEXT_DIM, bg);
  int rx = r.x + r.w - 8;
  int yTop = r.y + 6;
  tft.setCursor(rx - tft.textWidth(high), yTop);
  tft.print(high);
  tft.setCursor(rx - tft.textWidth(low), yTop + 9);
  tft.print(low);
}

static void renderValuesOnly() {
  if (currentScreen != SCREEN_FINANCE) return;
  MarketData d = readDataSnapshot();

  auto renderAsset = [&](ChartAsset a, const Rect &r, const String &v, bool hero) {
    String low, high;
    minMaxText(a, low, high);
    bool changed = !financeCacheValid || lastCardValue[(int)a] != v || lastCardLow[(int)a] != low ||
                   lastCardHigh[(int)a] != high;
    if (changed) {
      drawCardDynamic(r, v, low, high, hero);
      lastCardValue[(int)a] = v;
      lastCardLow[(int)a] = low;
      lastCardHigh[(int)a] = high;
    }
  };

  renderAsset(CHART_BTC_USD, heroCardRect(), "$ " + fmt2(d.btcUsd), true);
  renderAsset(CHART_BTC_BRL, gridCardRect(0, 0), "R$ " + fmt2(d.btcBrl), false);
  renderAsset(CHART_USD_BRL, gridCardRect(1, 0), fmt4(d.usdBrl), false);
  renderAsset(CHART_IBOV, gridCardRect(0, 1), fmt0(d.ibov), false);
  renderAsset(CHART_SP500, gridCardRect(1, 1), fmt1(d.sp500), false);
  renderAsset(CHART_VIX, gridCardRect(0, 2), fmt2(d.vix), false);
  renderAsset(CHART_GOLD, gridCardRect(1, 2), "$ " + fmt1(d.gold), false);

  updateFinanceHeaderWifi();
  financeCacheValid = true;
}

static void drawWeatherIcon(int x, int y, int code) {
  // Icones simples e baratos para ESP32/TFT.
  if (code == 0 || code == 1) {
    tft.fillCircle(x, y, 10, COLOR_WEATHER_TEXT);
    tft.fillCircle(x - 3, y - 3, 7, COLOR_BG);
    return;
  }
  if (code >= 51 || code >= 80) {
    tft.drawRoundRect(x - 12, y - 8, 24, 12, 4, COLOR_WEATHER_TEXT);
    tft.drawFastVLine(x - 8, y + 8, 6, COLOR_WEATHER_TEXT);
    tft.drawFastVLine(x, y + 8, 6, COLOR_WEATHER_TEXT);
    tft.drawFastVLine(x + 8, y + 8, 6, COLOR_WEATHER_TEXT);
    return;
  }
  // nublado padrão
  tft.drawRoundRect(x - 14, y - 8, 28, 14, 5, COLOR_WEATHER_TEXT);
}

static void drawWeatherLayout() {
  if (weatherLayoutDrawn) return;
  tft.fillScreen(COLOR_BG);
  tft.fillRect(0, 0, tft.width(), 24, COLOR_BG);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_WEATHER_TEXT, COLOR_BG);
  tft.setCursor(6, 8);
  tft.print("MENU");
  tft.setCursor(52, 8);
  tft.print("Goiania (GO)");

  Rect hero = {8, 28, tft.width() - 16, 48};
  tft.drawRoundRect(hero.x, hero.y, hero.w, hero.h, 8, COLOR_WEATHER_BORDER);

  Rect g1 = {8, 80, (tft.width() - 22) / 2, 36};
  Rect g2 = {g1.x + g1.w + 6, 80, g1.w, 36};
  Rect g3 = {8, 122, g1.w, 36};
  Rect g4 = {g2.x, 122, g1.w, 36};
  Rect g5 = {8, 164, g1.w, 36};
  Rect g6 = {g2.x, 164, g1.w, 36};
  Rect cards[] = {g1, g2, g3, g4, g5, g6};
  for (Rect r : cards) tft.drawRoundRect(r.x, r.y, r.w, r.h, 7, COLOR_WEATHER_BORDER);

  tft.drawRoundRect(8, 204, tft.width() - 16, 24, 7, COLOR_WEATHER_BORDER);
  tft.fillRect(0, 230, tft.width(), 10, COLOR_BG);
  weatherLayoutDrawn = true;
}

static void renderWeatherDynamic() {
  if (currentScreen != SCREEN_WEATHER) return;
  drawWeatherLayout();

  WeatherData w = readWeatherSnapshot();
  struct tm ti;
  bool hasTime = getLocalTime(&ti, 20);
  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t textSize, uint16_t fg) {
    if (cache == next) return;
    tft.fillRect(x, y, wpx, hpx, COLOR_BG);
    tft.setTextColor(fg, COLOR_BG);
    tft.setTextSize(textSize);
    tft.setCursor(x, y);
    tft.print(next);
    cache = next;
  };

  if (hasTime && ti.tm_sec != lastClockSecond) {
    lastClockSecond = ti.tm_sec;
    char clockLine[48];
    snprintf(clockLine, sizeof(clockLine), "%s %02d/%02d  %02d:%02d:%02d", weekdayPt(ti.tm_wday),
             ti.tm_mday, ti.tm_mon + 1, ti.tm_hour, ti.tm_min, ti.tm_sec);
    drawIfChanged(lastWeatherClock, String(clockLine), 184, 8, tft.width() - 186, 12, 1,
                  COLOR_WEATHER_DIM);
  }

  // Hero (incremental redraw)
  drawIfChanged(lastWeatherHeroTemp, isnan(w.tempC) ? "--.- C" : String(w.tempC, 1) + " C", 14, 34,
                tft.width() - 72, 16, 2, COLOR_WEATHER_TEXT);
  drawIfChanged(lastWeatherHeroCond, w.condition[0] ? String(w.condition) : String("--"), 14, 55,
                tft.width() - 72, 10, 1, COLOR_WEATHER_DIM);
  drawIfChanged(lastWeatherHeroFeels,
                String("Sens ") + (isnan(w.feelsC) ? "--.-" : String(w.feelsC, 1)) + " C", 14, 66,
                tft.width() - 72, 10, 1, COLOR_WEATHER_DIM);

  int iconCode = 3;
  if (strcmp(w.condition, "Ceu limpo") == 0 || strcmp(w.condition, "Pred. limpo") == 0) iconCode = 0;
  if (strstr(w.condition, "chuva") != nullptr || strstr(w.condition, "Pancadas") != nullptr) iconCode = 80;
  if (iconCode != lastWeatherIconCode) {
    tft.fillRect(tft.width() - 58, 34, 34, 32, COLOR_BG);
    drawWeatherIcon(tft.width() - 40, 50, iconCode);
    lastWeatherIconCode = iconCode;
  }

  auto drawMetric = [&](int idx, int x, int y, const char *label, const String &val) {
    String next = String(label) + "|" + val;
    if (lastWeatherMetric[idx] == next) return;
    tft.fillRect(x + 4, y + 4, (tft.width() - 22) / 2 - 8, 28, COLOR_BG);
    tft.setTextColor(COLOR_WEATHER_DIM, COLOR_BG);
    tft.setCursor(x + 6, y + 6);
    tft.print(label);
    tft.setTextColor(COLOR_WEATHER_TEXT, COLOR_BG);
    tft.setCursor(x + 6, y + 18);
    tft.print(val);
    lastWeatherMetric[idx] = next;
  };

  int cw = (tft.width() - 22) / 2;
  drawMetric(0, 8, 80, "Umidade", isnan(w.humidity) ? "-- %" : String((int)round(w.humidity)) + " %");
  drawMetric(1, 8 + cw + 6, 80, "Vento",
             isnan(w.windKmh) ? "--" : String(w.windKmh, 1) + " km/h " + windDirectionPt(w.windDirDeg));
  drawMetric(2, 8, 122, "Chuva", isnan(w.rainProbPct) ? "-- %" : String((int)round(w.rainProbPct)) + " %");
  drawMetric(3, 8 + cw + 6, 122, "Pressao",
             isnan(w.pressureHpa) ? "-- hPa" : String((int)round(w.pressureHpa)) + " hPa");
  drawMetric(4, 8, 164, "UV", isnan(w.uv) ? "--" : String(w.uv, 1));
  drawMetric(5, 8 + cw + 6, 164, "Precip",
             isnan(w.precipMm) ? "-- mm" : String(w.precipMm, 1) + " mm");

  // Previsao curta + sol + lua
  String line1 = "Prev 12h ";
  for (int i = 0; i < 2; ++i) {
    if (i > 0) line1 += "  ";
    line1 += (w.hourLabel[i][0] ? String(w.hourLabel[i]) : String("--:--"));
    line1 += " ";
    line1 += (isnan(w.hourTemp[i]) ? String("--") : String(w.hourTemp[i], 0));
    line1 += "C/";
    line1 += (isnan(w.hourRain[i]) ? String("--") : String(w.hourRain[i], 0));
    line1 += "%";
  }
  drawIfChanged(lastWeatherLine1, line1, 14, 208, tft.width() - 28, 9, 1, COLOR_WEATHER_DIM);

  String line2 = "Sol ";
  line2 += (w.sunrise[0] ? String(w.sunrise) : String("--:--"));
  line2 += "/";
  line2 += (w.sunset[0] ? String(w.sunset) : String("--:--"));
  line2 += "  Lua ";
  line2 += (w.moonPhase[0] ? String(w.moonPhase) : String("--"));
  line2 += " ";
  if (w.moonIllumPct >= 0) {
    line2 += String(w.moonIllumPct);
    line2 += "%";
  } else {
    line2 += "--";
  }
  drawIfChanged(lastWeatherLine2, line2, 14, 218, tft.width() - 28, 9, 1, COLOR_WEATHER_DIM);

  uint32_t ageMin = (w.lastSuccessMs > 0) ? ((millis() - w.lastSuccessMs) / 60000UL) : 9999;
  String footer;
  if (w.valid) {
    footer = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF") + " | Atualizado ha " +
             String(ageMin) + " min";
    if (ageMin > 40) footer += " (stale)";
  } else {
    footer = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF") + " | sem dados";
  }
  if (strlen(w.lastError) > 0) footer = String("Erro: ") + w.lastError;
  if (footer != lastWeatherFooter) {
    tft.fillRect(0, 230, tft.width(), 10, COLOR_BG);
    tft.setTextColor(COLOR_WEATHER_DIM, COLOR_BG);
    tft.setCursor(4, 232);
    tft.print(footer);
    lastWeatherFooter = footer;
  }
}

static String chartCurrentValueText(ChartAsset a) {
  MarketData d = readDataSnapshot();
  switch (a) {
    case CHART_BTC_USD:
      return "$ " + fmt2(d.btcUsd);
    case CHART_BTC_BRL:
      return "R$ " + fmt2(d.btcBrl);
    case CHART_USD_BRL:
      return fmt4(d.usdBrl);
    case CHART_IBOV:
      return fmt0(d.ibov);
    case CHART_SP500:
      return fmt1(d.sp500);
    case CHART_VIX:
      return fmt2(d.vix);
    case CHART_GOLD:
      return "$ " + fmt1(d.gold);
    default:
      return "--";
  }
}

static void renderChartScreen() {
  tft.fillScreen(COLOR_BG);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_TEXT, COLOR_BG);

  tft.fillRect(0, 0, tft.width(), 24, COLOR_CARD_HERO);
  tft.setCursor(8, 8);
  tft.print(assetChartTitle(currentChartAsset));
  tft.setCursor(tft.width() - 86, 8);
  tft.print("tap: voltar");

  tft.setTextSize(2);
  tft.setCursor(8, 30);
  tft.print(chartCurrentValueText(currentChartAsset));

  int x0 = 10, y0 = 70;
  int w = tft.width() - 20;
  int h = tft.height() - 95;
  tft.drawRect(x0, y0, w, h, COLOR_BORDER);

  float local[24];
  int count = 0;
  portENTER_CRITICAL(&gMux);
  count = gSeriesCount[(int)currentChartAsset];
  if (count > 24) count = 24;
  for (int i = 0; i < count; ++i) local[i] = gSeries[(int)currentChartAsset][i];
  portEXIT_CRITICAL(&gMux);

  if (count >= 2) {
    float minV = 1e12f, maxV = -1e12f;
    for (int i = 0; i < count; ++i) {
      if (local[i] < minV) minV = local[i];
      if (local[i] > maxV) maxV = local[i];
    }
    if (maxV - minV < 0.01f) {
      maxV += 0.01f;
      minV -= 0.01f;
    }

    int lx = -1, ly = -1;
    for (int i = 0; i < count; ++i) {
      float t = (float)i / (float)(count - 1);
      int x = x0 + 2 + (int)(t * (w - 4));
      float norm = (local[i] - minV) / (maxV - minV);
      int y = y0 + h - 2 - (int)(norm * (h - 4));
      if (lx >= 0) tft.drawLine(lx, ly, x, y, COLOR_TEXT);
      lx = x;
      ly = y;
    }

    tft.setTextSize(1);
    tft.setTextColor(COLOR_TEXT_DIM, COLOR_BG);
    tft.setCursor(x0, y0 + h + 2);
    tft.print("min ");
    tft.print(String(minV, 2));
    tft.setCursor(x0 + w - 90, y0 + h + 2);
    tft.print("max ");
    tft.print(String(maxV, 2));
  } else {
    tft.setTextSize(1);
    tft.setCursor(x0 + 8, y0 + 8);
    tft.print("Aguardando historico...");
  }
}

static void switchToMenu() {
  currentScreen = SCREEN_MENU;
  menuDrawn = false;
  drawMenuScreen();
}

static void switchToFinanceHome() {
  currentScreen = SCREEN_FINANCE;
  financeLayoutDrawn = false;
  financeCacheValid = false;
  drawFinanceLayout();
  renderValuesOnly();
}

static void switchToChart() {
  currentScreen = SCREEN_CHART;
  renderChartScreen();
}

static void switchToWeather() {
  currentScreen = SCREEN_WEATHER;
  weatherLayoutDrawn = false;
  lastClockSecond = -1;
  lastWeatherFooter = "";
  lastWeatherClock = "";
  lastWeatherHeroTemp = "";
  lastWeatherHeroCond = "";
  lastWeatherHeroFeels = "";
  for (int i = 0; i < 6; ++i) lastWeatherMetric[i] = "";
  lastWeatherLine1 = "";
  lastWeatherLine2 = "";
  lastWeatherIconCode = -1;
  drawWeatherLayout();
  renderWeatherDynamic();
}

// -------- touch --------
static uint16_t touchReadRawChannel(uint8_t command) {
  digitalWrite(PIN_TOUCH_CS, LOW);

  for (int i = 7; i >= 0; --i) {
    digitalWrite(PIN_TOUCH_MOSI, (command >> i) & 0x01);
    digitalWrite(PIN_TOUCH_SCLK, HIGH);
    digitalWrite(PIN_TOUCH_SCLK, LOW);
  }

  uint16_t v = 0;
  for (int i = 0; i < 16; ++i) {
    digitalWrite(PIN_TOUCH_SCLK, HIGH);
    v = (v << 1) | (digitalRead(PIN_TOUCH_MISO) ? 1 : 0);
    digitalWrite(PIN_TOUCH_SCLK, LOW);
  }

  digitalWrite(PIN_TOUCH_CS, HIGH);
  return (v >> 3) & 0x0FFF;
}

static bool readTouchPoint(uint16_t &x, uint16_t &y) {
  bool irqTouch = (digitalRead(PIN_TOUCH_IRQ) == LOW);
  uint16_t z1 = touchReadRawChannel(0xB0);
  uint16_t z2 = touchReadRawChannel(0xC0);
  bool pressureTouch = (z1 > 20 && z1 < 4090 && z2 > 20 && z2 < 4090);
  if (!irqTouch && !pressureTouch) return false;

  uint16_t sx[5], sy[5];
  for (int i = 0; i < 5; ++i) {
    sx[i] = touchReadRawChannel(0xD0);
    sy[i] = touchReadRawChannel(0x90);
  }

  for (int i = 1; i < 5; ++i) {
    uint16_t kx = sx[i], ky = sy[i];
    int j = i - 1;
    while (j >= 0 && sx[j] > kx) {
      sx[j + 1] = sx[j];
      --j;
    }
    sx[j + 1] = kx;
    j = i - 1;
    while (j >= 0 && sy[j] > ky) {
      sy[j + 1] = sy[j];
      --j;
    }
    sy[j + 1] = ky;
  }

  uint16_t rx = sx[2], ry = sy[2];
  if (rx < 100 || rx > 4000 || ry < 100 || ry > 4000) return false;

  const int rawXMin = 250, rawXMax = 3850, rawYMin = 220, rawYMax = 3800;
  long mx = map((long)ry, rawYMin, rawYMax, 0, tft.width() - 1);
  long my = map((long)rx, rawXMin, rawXMax, tft.height() - 1, 0);

  if (mx < 0) mx = 0;
  if (mx >= tft.width()) mx = tft.width() - 1;
  if (my < 0) my = 0;
  if (my >= tft.height()) my = tft.height() - 1;

  x = (uint16_t)mx;
  y = (uint16_t)my;
  return true;
}

static void handleHomeTouch(int x, int y) {
  // MENU button (calibrated with fallback area)
  if (isNearTouchPoint(x, y, menuTouchX[0], menuTouchY[0], 36) ||
      pointInRect(x, y, menuButtonRect())) {
    switchToMenu();
    return;
  }

  if (calibrationIndex < CHART_COUNT) {
    ChartAsset a = CALIBRATION_ORDER[calibrationIndex];
    calTouchX[(int)a] = x;
    calTouchY[(int)a] = y;
    calibrationIndex++;
    if (calibrationIndex >= CHART_COUNT) saveCalibrationToNvs();

    drawFinanceHeader();
    financeCacheValid = false;
    renderValuesOnly();
    return;
  }

  ChartAsset tapped = CHART_COUNT;
  if (findTouchedAssetByCalibration(x, y, tapped)) {
    currentChartAsset = tapped;
    switchToChart();
  }
}

static void handleMenuTouch(int x, int y) {
  // Calibracao de menu travada: nao reabre em runtime.

  int best = -1;
  int bestCard = -1;
  long bestD2 = 0x7fffffff;
  for (int slot = 1; slot < MENU_TOUCH_COUNT; ++slot) {
    int cardIdx = menuCalSlotToCardIndex(slot);
    int dx = x - menuTouchX[slot];
    int dy = y - menuTouchY[slot];
    long d2 = (long)dx * dx + (long)dy * dy;
    if (d2 < bestD2) {
      bestD2 = d2;
      best = slot;
      bestCard = cardIdx;
    }
  }

  if (best >= 0 && bestD2 <= (long)70 * 70) {
    if (bestCard == 2) switchToFinanceHome();
    if (bestCard == 3) switchToWeather();
    return;
  }
}

static void handleWeatherTouch(int x, int y) {
  if (isNearTouchPoint(x, y, menuTouchX[0], menuTouchY[0], 36) || pointInRect(x, y, menuButtonRect())) {
    switchToMenu();
    return;
  }
}

static void handleTouchInput() {
  uint16_t tx = 0, ty = 0;
  bool down = readTouchPoint(tx, ty);
  uint32_t now = millis();

  if (down && !touchWasDown) {
    touchStartX = tx;
    touchStartY = ty;
    touchStartMs = now;
    touchStartScreen = currentScreen;
    touchTapCandidate = true;
    touchActionLocked = false;
  }

  if (down && touchTapCandidate) {
    int dx = (int)tx - (int)touchStartX;
    int dy = (int)ty - (int)touchStartY;
    if ((dx * dx + dy * dy) > (14 * 14)) touchTapCandidate = false;
  }

  if (down && !touchActionLocked && touchTapCandidate && (now - lastTouchEventMs > 120)) {
    touchActionLocked = true;
    lastTouchEventMs = now;

    if (touchStartScreen == SCREEN_MENU) {
      handleMenuTouch((int)touchStartX, (int)touchStartY);
    } else if (touchStartScreen == SCREEN_FINANCE) {
      handleHomeTouch((int)touchStartX, (int)touchStartY);
    } else if (touchStartScreen == SCREEN_WEATHER) {
      handleWeatherTouch((int)touchStartX, (int)touchStartY);
    } else if (touchStartScreen == SCREEN_CHART) {
      switchToFinanceHome();
    }
  }

  if (!down && touchWasDown) {
    touchTapCandidate = false;
    touchActionLocked = false;
  }

  touchWasDown = down;
}

// -------- setup/loop --------
void setup() {
  delay(120);

  pinMode(PIN_TFT_BL, OUTPUT);
  digitalWrite(PIN_TFT_BL, HIGH);

  pinMode(PIN_TOUCH_CS, OUTPUT);
  digitalWrite(PIN_TOUCH_CS, HIGH);
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);

  pinMode(PIN_TOUCH_SCLK, OUTPUT);
  digitalWrite(PIN_TOUCH_SCLK, LOW);
  pinMode(PIN_TOUCH_MOSI, OUTPUT);
  digitalWrite(PIN_TOUCH_MOSI, LOW);
  pinMode(PIN_TOUCH_MISO, INPUT);
  pinMode(PIN_TOUCH_IRQ, INPUT);

  tft.init();
  tft.setRotation(1);
  tft.invertDisplay(true);

  for (int i = 0; i < CHART_COUNT; ++i) {
    gSeriesCount[i] = 0;
    calTouchX[i] = -1;
    calTouchY[i] = -1;
    lastCardValue[i] = "";
    lastCardLow[i] = "";
    lastCardHigh[i] = "";
  }
  for (int i = 0; i < MENU_TOUCH_COUNT; ++i) {
    menuTouchX[i] = -1;
    menuTouchY[i] = -1;
  }

  bool loaded = loadCalibrationFromNvs();
  calibrationIndex = CHART_COUNT;  // calibracao de cards travada

  // Default/fallback UI calibration points if not loaded from NVS.
  if (menuTouchX[0] < 0 || menuTouchY[0] < 0) {
    menuTouchX[0] = 22;  // MENU button center
    menuTouchY[0] = 12;
  }
  for (int slot = 1; slot < MENU_TOUCH_COUNT; ++slot) {
    int cardIdx = menuCalSlotToCardIndex(slot);
    if (menuTouchX[slot] < 0 || menuTouchY[slot] < 0) {
      Rect r = dashboardCardRectByIndex(cardIdx);
      menuTouchX[slot] = r.x + r.w / 2;
      menuTouchY[slot] = r.y + r.h / 2;
    }
  }

  // Fallback dos toques dos ativos (caso NVS nao tenha calibracao valida).
  if (!loaded) {
    Rect rHero = heroCardRect();
    calTouchX[CHART_BTC_USD] = rHero.x + rHero.w / 2;
    calTouchY[CHART_BTC_USD] = rHero.y + rHero.h / 2;

    Rect r;
    r = gridCardRect(0, 0);
    calTouchX[CHART_BTC_BRL] = r.x + r.w / 2;
    calTouchY[CHART_BTC_BRL] = r.y + r.h / 2;
    r = gridCardRect(1, 0);
    calTouchX[CHART_USD_BRL] = r.x + r.w / 2;
    calTouchY[CHART_USD_BRL] = r.y + r.h / 2;
    r = gridCardRect(0, 1);
    calTouchX[CHART_IBOV] = r.x + r.w / 2;
    calTouchY[CHART_IBOV] = r.y + r.h / 2;
    r = gridCardRect(1, 1);
    calTouchX[CHART_SP500] = r.x + r.w / 2;
    calTouchY[CHART_SP500] = r.y + r.h / 2;
    r = gridCardRect(0, 2);
    calTouchX[CHART_VIX] = r.x + r.w / 2;
    calTouchY[CHART_VIX] = r.y + r.h / 2;
    r = gridCardRect(1, 2);
    calTouchX[CHART_GOLD] = r.x + r.w / 2;
    calTouchY[CHART_GOLD] = r.y + r.h / 2;
  }

  currentScreen = SCREEN_MENU;
  menuCalActive = false;
  menuCalIndex = MENU_TOUCH_COUNT;
  drawMenuScreen();

  xTaskCreatePinnedToCore(dataTask, "dataTask", 8192, nullptr, 1, &gDataTaskHandle, 0);

  lastUiRenderMs = millis();
}

void loop() {
  handleTouchInput();

  uint32_t now = millis();
  if (currentScreen == SCREEN_FINANCE && now - lastUiRenderMs >= UI_REFRESH_MS) {
    renderValuesOnly();
    lastUiRenderMs = now;
  }
  if (currentScreen == SCREEN_WEATHER && now - lastUiRenderMs >= 1000) {
    renderWeatherDynamic();
    lastUiRenderMs = now;
  }

  delay(10);
}
