#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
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
static const uint32_t SINGREH_FETCH_INTERVAL_MS = 600000;  // 10 min
static const uint32_t SINGREH_RETRY_FAIL_MS = 60000;       // 1 min on error
static const uint32_t ASTRO_FETCH_INTERVAL_MS = 21600000;  // 6 h
static const uint32_t ASTRO_RETRY_FAIL_MS = 300000;        // 5 min on error
static const uint32_t RES_FETCH_INTERVAL_MS = 1800000;     // 30 min
static const uint32_t RES_RETRY_FAIL_MS = 300000;          // 5 min on error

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

enum ScreenMode {
  SCREEN_MENU = 0,
  SCREEN_FINANCE = 1,
  SCREEN_CHART = 2,
  SCREEN_WEATHER = 3,
  SCREEN_SINGREH = 4,
  SCREEN_ASTRO = 5,
  SCREEN_STATUS = 6,
  SCREEN_RESERVATORIOS = 7
};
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

struct SingrehData {
  bool valid;
  char stationCode[12];
  char stationName[40];
  char stationCityUf[28];
  char riverName[36];
  float levelM;
  float deltaLevelM;
  float flowM3s;
  float rain24hMm;
  float rain7dMm;
  int trend;  // -1 down, 0 stable, +1 up
  char lastDataTime[20];
  uint32_t lastSuccessMs;
  char source[24];
  char lastError[96];
  float levelHist[48];
  int levelHistCount;
};

struct AstroData {
  bool valid;
  char sunrise[6];
  char sunset[6];
  char dayLength[9];
  char civilBegin[6];
  char civilEnd[6];
  char nautBegin[6];
  char nautEnd[6];
  char astroBegin[6];
  char astroEnd[6];
  char moonPhase[16];
  int moonIllumPct;
  float moonAgeDays;
  char planetStatus[5][14];  // Mercury, Venus, Mars, Jupiter, Saturn
  char eventDate[5][12];
  char eventTitle[5][28];
  int eventCount;
  uint32_t lastSuccessMs;
  char source[24];
  char lastError[96];
};

enum ApiEndpointId {
  API_AWESOME = 0,
  API_BINANCE,
  API_YAHOO,
  API_OPEN_METEO,
  API_WTTR,
  API_SINGREH,
  API_SUNRISE,
  API_VISIBLE_PLANETS,
  API_ONS,
  API_OTHER,
  API_COUNT
};

struct ApiMetric {
  uint32_t lastLatencyMs;
  int lastHttpCode;
  uint32_t lastOkMs;
  uint32_t lastErrMs;
  uint32_t okCount;
  uint32_t failCount;
  char lastErrMsg[48];
};

struct SystemMetrics {
  wl_status_t wifiStatus;
  int32_t rssi;
  char ssid[33];
  char ip[16];
  char gw[16];
  char dns[16];
  char mac[18];
  uint32_t freeHeap;
  uint32_t minFreeHeap;
  uint32_t heapSize;
  uint32_t largestBlock;
  uint32_t psramSize;
  uint32_t psramFree;
  uint32_t flashSize;
  uint32_t sketchSize;
  uint32_t cpuMhz;
  float cpuTempC;
  bool tempSupported;
  uint32_t bootCount;
  char resetReason[24];
  uint32_t bootMs;
};

struct TrendBuffer {
  float points[16];
  int count;
};

struct ReservatorioItem {
  char id[10];
  char nome[24];
  char municipio[20];
  char bacia[20];
  bool valid;
  float volumeUtilPct;
  float nivelM;
  char metricLabel[12];
  int trend;       // -1,0,+1
  float delta;
  char lastDate[11];
  uint32_t lastSuccessMs;
  char source[10];
  char supplyStatus[16];
  char supplyNote[60];
  TrendBuffer trendBuf;
};

enum FailureSource {
  FAIL_NONE = 0,
  FAIL_WIFI,
  FAIL_DNS,
  FAIL_HTTP,
  FAIL_PARSE,
  FAIL_TIMEOUT
};

static ScreenMode currentScreen = SCREEN_MENU;
static ChartAsset currentChartAsset = CHART_BTC_USD;

static MarketData gData = {NAN, NAN, NAN, NAN, NAN, NAN, NAN, 0};
static float gSeries[CHART_COUNT][24];
static int gSeriesCount[CHART_COUNT];
static String gStatus = "Inicializando";
static WeatherData gWeather = {};
static SingrehData gSingreh = {};
static AstroData gAstro = {};
static SystemMetrics gSys = {};
static ReservatorioItem gReserv[8];
static int gReservCount = 0;
static uint32_t gReservLastOkMs = 0;
static char gReservLastErr[96] = "";
static ApiMetric gApiMetrics[API_COUNT];
static FailureSource gLastFailureSource = FAIL_NONE;
static char gLastFailureDetail[80] = "";
static uint32_t gLastFailureMs = 0;
static uint32_t gLastAnyApiOkMs = 0;

static portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t gDataTaskHandle = nullptr;
static bool gTimeSynced = false;
static uint32_t gLastTimeSyncTryMs = 0;
static volatile bool gSingrehForceRefresh = false;
static volatile bool gSingrehStrictSelect = false;
static int gSingrehPreferredIndex = 0;

static const char *SINGREH_GO_STATIONS[] = {
    "60642000",  // CAPTACAO JOAO LEITE (GOIANIA)
    "25090000",  // FAZENDA PACIENCIA - RIO VERMELHO (GOIAS)
    "25100000",  // BALNEARIO CACHOEIRA GRANDE - RIO VERMELHO (GOIAS)
    "20096000",  // PONTE DA DELEGACIA - RIO DAS ALMAS (PIRENOPOLIS)
    "20100000",  // JARAGUA - RIO DAS ALMAS
    "01749015",  // UHE ITUMBIARA PIRACANJUBA
    "20920080"   // UHE SERRA DA MESA BARRAMENTO
};
static const int SINGREH_GO_STATION_COUNT =
    (int)(sizeof(SINGREH_GO_STATIONS) / sizeof(SINGREH_GO_STATIONS[0]));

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
static bool singrehLayoutDrawn = false;
static bool astroLayoutDrawn = false;
static bool statusLayoutDrawn = false;
static bool reservLayoutDrawn = false;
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
static String lastSingrehHeaderClock = "";
static String lastSingrehHero1 = "";
static String lastSingrehHero2 = "";
static String lastSingrehHero3 = "";
static String lastSingrehMetric[6];
static String lastSingrehFooter = "";
static String lastAstroClock = "";
static String lastAstroMoon1 = "";
static String lastAstroMoon2 = "";
static String lastAstroSun = "";
static String lastAstroTw1 = "";
static String lastAstroTw2 = "";
static String lastAstroTw3 = "";
static String lastAstroPlanet[5];
static String lastAstroEvent[5];
static String lastAstroFooter = "";
static String lastStatusHeader = "";
static String lastStatusUptime = "";
static String lastStatusWifi = "";
static String lastStatusMem = "";
static String lastStatusSys = "";
static String lastStatusStorage = "";
static String lastStatusApi[5];
static String lastStatusFooter = "";
static String lastStatusLine8 = "";
static String lastStatusLine9 = "";
static String lastStatusLine10 = "";
static String lastStatusFail = "";
static String lastReservHeader = "";
static String lastReservHero = "";
static String lastReservLine[8];
static String lastReservLine2[8];
static String lastReservFooter = "";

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
static const int SINGREH_TOUCH_COUNT = 2;  // MENU, PROX
static int singrehTouchX[SINGREH_TOUCH_COUNT];
static int singrehTouchY[SINGREH_TOUCH_COUNT];
static bool singrehCalActive = false;
static int singrehCalIndex = 0;
static bool forceSingrehCalOnNextOpen = false;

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

static const char *failureSourceName(FailureSource s) {
  switch (s) {
    case FAIL_WIFI:
      return "WIFI";
    case FAIL_DNS:
      return "DNS";
    case FAIL_HTTP:
      return "HTTP";
    case FAIL_PARSE:
      return "PARSE";
    case FAIL_TIMEOUT:
      return "TIMEOUT";
    default:
      return "NONE";
  }
}

static const char *resetReasonName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:
      return "POWERON";
    case ESP_RST_SW:
      return "SW";
    case ESP_RST_PANIC:
      return "PANIC";
    case ESP_RST_INT_WDT:
      return "INT_WDT";
    case ESP_RST_TASK_WDT:
      return "TASK_WDT";
    case ESP_RST_WDT:
      return "WDT";
    case ESP_RST_DEEPSLEEP:
      return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:
      return "BROWNOUT";
    default:
      return "OTHER";
  }
}

static ApiEndpointId endpointFromUrl(const String &url) {
  if (url.indexOf("awesomeapi") >= 0) return API_AWESOME;
  if (url.indexOf("binance.com") >= 0) return API_BINANCE;
  if (url.indexOf("finance.yahoo.com") >= 0) return API_YAHOO;
  if (url.indexOf("open-meteo.com") >= 0) return API_OPEN_METEO;
  if (url.indexOf("wttr.in") >= 0) return API_WTTR;
  if (url.indexOf("ana.gov.br") >= 0) return API_SINGREH;
  if (url.indexOf("sunrise-sunset.org") >= 0) return API_SUNRISE;
  if (url.indexOf("visibleplanets.dev") >= 0) return API_VISIBLE_PLANETS;
  if (url.indexOf("ons-aws-prod-opendata") >= 0) return API_ONS;
  return API_OTHER;
}

static const char *endpointShortName(ApiEndpointId id) {
  switch (id) {
    case API_AWESOME:
      return "FX";
    case API_BINANCE:
      return "BTC";
    case API_YAHOO:
      return "YF";
    case API_OPEN_METEO:
      return "WEA";
    case API_WTTR:
      return "WTTR";
    case API_SINGREH:
      return "SING";
    case API_SUNRISE:
      return "SUN";
    case API_VISIBLE_PLANETS:
      return "PLAN";
    case API_ONS:
      return "ONS";
    default:
      return "OTH";
  }
}

static void recordFailure(FailureSource src, const String &detail) {
  portENTER_CRITICAL(&gMux);
  gLastFailureSource = src;
  gLastFailureMs = millis();
  strncpy(gLastFailureDetail, detail.c_str(), sizeof(gLastFailureDetail) - 1);
  gLastFailureDetail[sizeof(gLastFailureDetail) - 1] = '\0';
  portEXIT_CRITICAL(&gMux);
}

static void recordApiResult(ApiEndpointId id, int httpCode, uint32_t latencyMs, bool ok,
                            const String &errMsg) {
  if (id < 0 || id >= API_COUNT) id = API_OTHER;
  portENTER_CRITICAL(&gMux);
  ApiMetric &m = gApiMetrics[(int)id];
  m.lastLatencyMs = latencyMs;
  m.lastHttpCode = httpCode;
  if (ok) {
    m.lastOkMs = millis();
    gLastAnyApiOkMs = m.lastOkMs;
    m.okCount++;
    m.lastErrMsg[0] = '\0';
  } else {
    m.lastErrMs = millis();
    m.failCount++;
    strncpy(m.lastErrMsg, errMsg.c_str(), sizeof(m.lastErrMsg) - 1);
    m.lastErrMsg[sizeof(m.lastErrMsg) - 1] = '\0';
  }
  portEXIT_CRITICAL(&gMux);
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

static SingrehData readSingrehSnapshot() {
  SingrehData snap;
  portENTER_CRITICAL(&gMux);
  snap = gSingreh;
  portEXIT_CRITICAL(&gMux);
  return snap;
}

static AstroData readAstroSnapshot() {
  AstroData snap;
  portENTER_CRITICAL(&gMux);
  snap = gAstro;
  portEXIT_CRITICAL(&gMux);
  return snap;
}

static SystemMetrics readSystemSnapshot() {
  SystemMetrics snap;
  portENTER_CRITICAL(&gMux);
  snap = gSys;
  portEXIT_CRITICAL(&gMux);
  return snap;
}

static ApiMetric readApiMetric(ApiEndpointId id) {
  ApiMetric snap = {};
  if (id < 0 || id >= API_COUNT) return snap;
  portENTER_CRITICAL(&gMux);
  snap = gApiMetrics[(int)id];
  portEXIT_CRITICAL(&gMux);
  return snap;
}

static void readReservSnapshot(ReservatorioItem *outArr, int &outCount, uint32_t &outLastOk, String &outErr) {
  outCount = 0;
  outLastOk = 0;
  outErr = "";
  portENTER_CRITICAL(&gMux);
  outCount = gReservCount;
  if (outCount > 8) outCount = 8;
  for (int i = 0; i < outCount; ++i) outArr[i] = gReserv[i];
  outLastOk = gReservLastOkMs;
  outErr = String(gReservLastErr);
  portEXIT_CRITICAL(&gMux);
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

static float parseXmlFloat(String s) {
  s.trim();
  if (s.length() == 0) return NAN;
  s.replace(",", ".");
  return s.toFloat();
}

static String extractXmlTagValue(const String &src, const char *tag, int from = 0) {
  String openTag = "<" + String(tag) + ">";
  String closeTag = "</" + String(tag) + ">";
  int p1 = src.indexOf(openTag, from);
  if (p1 < 0) return "";
  p1 += openTag.length();
  int p2 = src.indexOf(closeTag, p1);
  if (p2 < 0) return "";
  return src.substring(p1, p2);
}

static time_t parseDataHoraAna(const String &dt) {
  // formato esperado: YYYY-MM-DD HH:MM:SS
  if (dt.length() < 19) return 0;
  struct tm t = {};
  t.tm_year = dt.substring(0, 4).toInt() - 1900;
  t.tm_mon = dt.substring(5, 7).toInt() - 1;
  t.tm_mday = dt.substring(8, 10).toInt();
  t.tm_hour = dt.substring(11, 13).toInt();
  t.tm_min = dt.substring(14, 16).toInt();
  t.tm_sec = dt.substring(17, 19).toInt();
  t.tm_isdst = -1;
  return mktime(&t);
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

static float calcMoonAgeDays(time_t nowLocal) {
  const double synodic = 29.53058867;
  double jd = 2440587.5 + ((double)nowLocal / 86400.0);
  double days = jd - 2451550.1;
  double age = fmod(days, synodic);
  if (age < 0) age += synodic;
  return (float)age;
}

static void isoToHHMM(const String &iso, char out[6]) {
  if (iso.length() < 16) {
    strcpy(out, "--:--");
    return;
  }
  out[0] = iso[11];
  out[1] = iso[12];
  out[2] = ':';
  out[3] = iso[14];
  out[4] = iso[15];
  out[5] = '\0';
}

static void formatDayLength(uint32_t sec, char out[9]) {
  uint32_t h = sec / 3600UL;
  uint32_t m = (sec % 3600UL) / 60UL;
  uint32_t s = sec % 60UL;
  snprintf(out, 9, "%02lu:%02lu:%02lu", (unsigned long)h, (unsigned long)m, (unsigned long)s);
}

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
    int m = 0, d = 0;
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

static bool fetchMoonWttr(char outPhase[16], int &outIllumPct, String &errOut) {
  String payload;
  if (!fetchWttrPayload(payload, errOut)) {
    errOut = "MOON: " + errOut;
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    errOut = "MOON parse";
    recordFailure(FAIL_PARSE, "MOON parse");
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
  prefs.putBool("sing_valid", true);
  for (int i = 0; i < SINGREH_TOUCH_COUNT; ++i) {
    String kx = "sx" + String(i);
    String ky = "sy" + String(i);
    prefs.putInt(kx.c_str(), singrehTouchX[i]);
    prefs.putInt(ky.c_str(), singrehTouchY[i]);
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
  bool singValid = prefs.getBool("sing_valid", false);
  if (singValid) {
    for (int i = 0; i < SINGREH_TOUCH_COUNT; ++i) {
      String kx = "sx" + String(i);
      String ky = "sy" + String(i);
      int x = prefs.getInt(kx.c_str(), -1);
      int y = prefs.getInt(ky.c_str(), -1);
      if (x < 0 || y < 0) {
        singValid = false;
        break;
      }
      singrehTouchX[i] = x;
      singrehTouchY[i] = y;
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
  recordFailure(FAIL_WIFI, "reconectando");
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
  ApiEndpointId ep = endpointFromUrl(url);
  uint32_t t0 = millis();
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  if (!http.begin(client, url)) {
    errOut = "HTTP begin falhou";
    uint32_t dt = millis() - t0;
    recordApiResult(ep, -1, dt, false, errOut);
    recordFailure(FAIL_DNS, String(endpointShortName(ep)) + " begin");
    return false;
  }

  http.setUserAgent("ESP32-TFT-Market/solid-1.0");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(ep == API_SINGREH ? 12000 : 5000);
  http.addHeader("Accept", "application/json");

  int code = http.GET();
  if (code != 200) {
    errOut = "HTTP " + String(code);
    uint32_t dt = millis() - t0;
    recordApiResult(ep, code, dt, false, errOut);
    recordFailure(code == -11 ? FAIL_TIMEOUT : FAIL_HTTP,
                  String(endpointShortName(ep)) + " " + errOut);
    http.end();
    return false;
  }

  payload = http.getString();
  uint32_t dt = millis() - t0;
  recordApiResult(ep, code, dt, true, "");
  http.end();
  return true;
}

static bool httpGetPlain(const String &url, String &payload, String &errOut) {
  ApiEndpointId ep = endpointFromUrl(url);
  uint32_t t0 = millis();
  HTTPClient http;
  if (!http.begin(url)) {
    errOut = "HTTP begin falhou";
    uint32_t dt = millis() - t0;
    recordApiResult(ep, -1, dt, false, errOut);
    recordFailure(FAIL_DNS, String(endpointShortName(ep)) + " begin");
    return false;
  }

  http.setUserAgent("ESP32-TFT-Market/solid-1.0");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(ep == API_SINGREH ? 12000 : 5000);
  http.addHeader("Accept", "application/json");

  int code = http.GET();
  if (code != 200) {
    errOut = "HTTP " + String(code);
    uint32_t dt = millis() - t0;
    recordApiResult(ep, code, dt, false, errOut);
    recordFailure(code == -11 ? FAIL_TIMEOUT : FAIL_HTTP,
                  String(endpointShortName(ep)) + " " + errOut);
    http.end();
    return false;
  }

  payload = http.getString();
  uint32_t dt = millis() - t0;
  recordApiResult(ep, code, dt, true, "");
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

static bool fetchAstronomyData(AstroData &out, String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "ASTRO: sem WiFi";
    return false;
  }

  // 1) Sol + crepusculos (fonte principal).
  String sunPayload;
  String sunErr;
  String sunUrl =
      "https://api.sunrise-sunset.org/json?lat=-16.6869&lng=-49.2648&date=today&formatted=0&tzid=America/Sao_Paulo";
  if (!httpGet(sunUrl, sunPayload, sunErr)) {
    errOut = "ASTRO sun: " + sunErr;
    return false;
  }

  JsonDocument sunDoc;
  if (deserializeJson(sunDoc, sunPayload)) {
    errOut = "ASTRO sun parse";
    recordFailure(FAIL_PARSE, "SUN parse");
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
  isoToHHMM(String((const char *)(rs["sunrise"] | "")), out.sunrise);
  isoToHHMM(String((const char *)(rs["sunset"] | "")), out.sunset);
  isoToHHMM(String((const char *)(rs["civil_twilight_begin"] | "")), out.civilBegin);
  isoToHHMM(String((const char *)(rs["civil_twilight_end"] | "")), out.civilEnd);
  isoToHHMM(String((const char *)(rs["nautical_twilight_begin"] | "")), out.nautBegin);
  isoToHHMM(String((const char *)(rs["nautical_twilight_end"] | "")), out.nautEnd);
  isoToHHMM(String((const char *)(rs["astronomical_twilight_begin"] | "")), out.astroBegin);
  isoToHHMM(String((const char *)(rs["astronomical_twilight_end"] | "")), out.astroEnd);
  uint32_t daySec = rs["day_length"] | 0;
  formatDayLength(daySec, out.dayLength);

  // 2) Lua (fase + iluminacao) por calculo local (robusto sem chave).
  if (isClockValid()) {
    time_t nowLocal = time(nullptr);
    calcMoonPhaseNow(nowLocal, out.moonPhase, out.moonIllumPct);
    out.moonAgeDays = calcMoonAgeDays(nowLocal);
  } else {
    strcpy(out.moonPhase, "--");
    out.moonIllumPct = -1;
    out.moonAgeDays = NAN;
  }

  // 3) Planetas visiveis (status simplificado).
  const char *planetNames[5] = {"Mercury", "Venus", "Mars", "Jupiter", "Saturn"};
  for (int i = 0; i < 5; ++i) {
    strcpy(out.planetStatus[i], "OFF");
  }

  String vpPayload;
  String vpErr;
  String vpUrl =
      "https://api.visibleplanets.dev/v3?latitude=-16.6869&longitude=-49.2648&aboveHorizon=false";
  if (httpGet(vpUrl, vpPayload, vpErr)) {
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

  // 4) Eventos (fallback local curado anual).
  loadAstroEventsFallback(out.eventTitle, out.eventDate, out.eventCount);

  out.lastSuccessMs = millis();
  strncpy(out.source, "Sunrise+VisibleP", sizeof(out.source) - 1);
  out.source[sizeof(out.source) - 1] = '\0';
  out.lastError[0] = '\0';
  return true;
}

static bool fetchEventsData(AstroData &out, String &errOut) {
  (void)errOut;
  loadAstroEventsFallback(out.eventTitle, out.eventDate, out.eventCount);
  return true;
}

static void updateWifiMetrics(SystemMetrics &s) {
  s.wifiStatus = WiFi.status();
  s.rssi = (s.wifiStatus == WL_CONNECTED) ? WiFi.RSSI() : -127;
  String ssid = WiFi.SSID();
  String ip = WiFi.localIP().toString();
  String gw = WiFi.gatewayIP().toString();
  String dns = WiFi.dnsIP().toString();
  String mac = WiFi.macAddress();
  strncpy(s.ssid, ssid.c_str(), sizeof(s.ssid) - 1);
  strncpy(s.ip, ip.c_str(), sizeof(s.ip) - 1);
  strncpy(s.gw, gw.c_str(), sizeof(s.gw) - 1);
  strncpy(s.dns, dns.c_str(), sizeof(s.dns) - 1);
  strncpy(s.mac, mac.c_str(), sizeof(s.mac) - 1);
  s.ssid[sizeof(s.ssid) - 1] = '\0';
  s.ip[sizeof(s.ip) - 1] = '\0';
  s.gw[sizeof(s.gw) - 1] = '\0';
  s.dns[sizeof(s.dns) - 1] = '\0';
  s.mac[sizeof(s.mac) - 1] = '\0';
}

static void collectSystemMetrics() {
  SystemMetrics next = {};
  next.bootMs = millis();
  next.freeHeap = ESP.getFreeHeap();
  next.minFreeHeap = ESP.getMinFreeHeap();
  next.heapSize = ESP.getHeapSize();
  next.largestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  next.psramSize = ESP.getPsramSize();
  next.psramFree = ESP.getFreePsram();
  next.flashSize = ESP.getFlashChipSize();
  next.sketchSize = ESP.getSketchSize();
  next.cpuMhz = ESP.getCpuFreqMHz();
#if defined(CONFIG_IDF_TARGET_ESP32)
  next.cpuTempC = temperatureRead();
  next.tempSupported = true;
#else
  next.cpuTempC = NAN;
  next.tempSupported = false;
#endif
  updateWifiMetrics(next);

  portENTER_CRITICAL(&gMux);
  next.bootCount = gSys.bootCount;
  strncpy(next.resetReason, gSys.resetReason, sizeof(next.resetReason) - 1);
  next.resetReason[sizeof(next.resetReason) - 1] = '\0';
  gSys = next;
  portEXIT_CRITICAL(&gMux);
}

static const char *RES_IDS[] = {
    "TOSMES",  // Serra da Mesa
    "PRITUM",  // Itumbiara
    "PRSSIM",  // Sao Simao
    "PNUCB4",  // Corumba-4
    "PNUCB3",  // Corumba-3
    "COCORU",  // Corumba
    "PNUSBL",  // Batalha
    "PRCDOU"   // C. Dourada
};
static const char *RES_NAMES[] = {"SERRA MESA", "ITUMBIARA", "SAO SIMAO", "CORUMBA 4",
                                  "CORUMBA 3", "CORUMBA", "BATALHA", "C. DOURADA"};
static const int RES_TARGET_COUNT = (int)(sizeof(RES_IDS) / sizeof(RES_IDS[0]));

static int findReservIndexById(const char *id) {
  for (int i = 0; i < RES_TARGET_COUNT; ++i) {
    if (strcmp(RES_IDS[i], id) == 0) return i;
  }
  return -1;
}

static void trendPush(TrendBuffer &tb, float v) {
  if (isnan(v)) return;
  if (tb.count < 16) {
    tb.points[tb.count++] = v;
    return;
  }
  for (int i = 1; i < 16; ++i) tb.points[i - 1] = tb.points[i];
  tb.points[15] = v;
}

static void updateReservatorioTrend(ReservatorioItem &it) {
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

static bool parseReservatoriosPayloadLine(char *line, ReservatorioItem *items, int itemCount) {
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

  ReservatorioItem &it = items[idx];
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

static bool fetchReservatoriosData(String &errOut) {
  if (WiFi.status() != WL_CONNECTED) {
    errOut = "RES: sem WiFi";
    recordFailure(FAIL_WIFI, "RES sem WiFi");
    return false;
  }

  auto tryFetchYear = [&](int year, ReservatorioItem *tmp, String &localErr) -> bool {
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
      recordApiResult(API_ONS, -1, millis() - t0, false, localErr);
      recordFailure(FAIL_DNS, "RES begin");
      return false;
    }
    http.setUserAgent("ESP32-Reservatorios/1.0");
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(15000);
    int code = http.GET();
    if (code != 200) {
      localErr = "RES HTTP " + String(code) + " y" + String(year);
      recordApiResult(API_ONS, code, millis() - t0, false, localErr);
      recordFailure(code == -11 ? FAIL_TIMEOUT : FAIL_HTTP, localErr);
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
      parseReservatoriosPayloadLine(buf, tmp, RES_TARGET_COUNT);
    }
    http.end();
    recordApiResult(API_ONS, 200, millis() - t0, true, "");
    return true;
  };

  ReservatorioItem tmp[8] = {};
  for (int i = 0; i < RES_TARGET_COUNT; ++i) {
    strncpy(tmp[i].id, RES_IDS[i], sizeof(tmp[i].id) - 1);
    strncpy(tmp[i].nome, RES_NAMES[i], sizeof(tmp[i].nome) - 1);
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
  for (int i = 0; i < RES_TARGET_COUNT; ++i) {
    if (tmp[i].valid) {
      anyValid = true;
      break;
    }
  }
  if (!anyValid) {
    errOut = "RES sem dados";
    recordFailure(FAIL_PARSE, errOut);
    return false;
  }

  portENTER_CRITICAL(&gMux);
  gReservCount = RES_TARGET_COUNT;
  for (int i = 0; i < RES_TARGET_COUNT; ++i) {
    gReserv[i] = tmp[i];
  }
  gReservLastOkMs = millis();
  gReservLastErr[0] = '\0';
  portEXIT_CRITICAL(&gMux);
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
      recordFailure(FAIL_PARSE, "FX parse");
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
      recordFailure(FAIL_PARSE, "BTC parse");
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
    recordFailure(FAIL_PARSE, "IDX parse");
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
    recordFailure(FAIL_PARSE, "WEA parse");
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
    recordFailure(FAIL_PARSE, "WTTR parse");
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

static bool fetchSingrehStationMeta(const char *stationCode, SingrehData &out, String &errOut) {
  String url =
      "https://www.ana.gov.br/telemetria1ws/ServiceANA.asmx/HidroInventario?codEstDE=" +
      String(stationCode) + "&codEstATE=" + String(stationCode) +
      "&tpEst=&nmEst=&nmRio=&codSubBacia=&codBacia=&nmMunicipio=&nmEstado=&sgResp=&sgOper=&telemetrica=";
  String payload;
  if (!httpGet(url, payload, errOut)) {
    errOut = "SINGREH meta: " + errOut;
    return false;
  }
  String name = extractXmlTagValue(payload, "Nome");
  String city = extractXmlTagValue(payload, "nmMunicipio");
  String state = extractXmlTagValue(payload, "nmEstado");
  String river = extractXmlTagValue(payload, "RioNome");

  if (name.length() == 0) name = "Estacao " + String(stationCode);
  if (city.length() == 0) city = "GO";
  if (state.length() == 0) state = "GO";
  if (river.length() == 0) river = "Rio N/D";

  strncpy(out.stationCode, stationCode, sizeof(out.stationCode) - 1);
  strncpy(out.stationName, name.c_str(), sizeof(out.stationName) - 1);
  String cityUf = city + "-" + state.substring(0, 2);
  strncpy(out.stationCityUf, cityUf.c_str(), sizeof(out.stationCityUf) - 1);
  strncpy(out.riverName, river.c_str(), sizeof(out.riverName) - 1);
  return true;
}

static bool fetchSingrehSeriesForStation(const char *stationCode, SingrehData &out, String &errOut) {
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
  if (!httpGet(url, payload, errOut)) {
    errOut = "SINGREH dados: " + errOut;
    return false;
  }
  if (payload.indexOf("<Error>") >= 0) {
    String msg = extractXmlTagValue(payload, "Error");
    errOut = "SINGREH dados: " + (msg.length() ? msg : String("sem dados"));
    return false;
  }

  float levelSamples[128];
  int levelCount = 0;
  float flowLast = NAN;
  float rain24 = 0.0f;
  float rain72 = 0.0f;
  String latestTime = "";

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

    String dt = extractXmlTagValue(row, "DataHora");
    float level = parseXmlFloat(extractXmlTagValue(row, "NivelFinal"));
    if (isnan(level) || level <= -90.0f) level = parseXmlFloat(extractXmlTagValue(row, "NivelSensor"));
    float flow = parseXmlFloat(extractXmlTagValue(row, "VazaoFinal"));
    float rain = parseXmlFloat(extractXmlTagValue(row, "ChuvaFinal"));
    if (isnan(rain)) rain = parseXmlFloat(extractXmlTagValue(row, "ChuvaAcumAdotada"));
    if (isnan(rain) || rain < 0) rain = 0.0f;

    time_t tRow = parseDataHoraAna(dt);
    if (tRow > 0) {
      if ((now - tRow) <= (24 * 3600)) rain24 += rain;
      if ((now - tRow) <= (72 * 3600)) rain72 += rain;
    }

    if (!isnan(level) && level > -90.0f) {
      if (levelCount < 128) levelSamples[levelCount++] = level / 100.0f;  // cm -> m
      if (latestTime.length() == 0 && dt.length() > 0) latestTime = dt;
      if (!isnan(flow) && flow > 0.0f && isnan(flowLast)) flowLast = flow;
    }
  }

  if (levelCount < 2) {
    errOut = "SINGREH: sem serie valida";
    return false;
  }

  // dados chegam do mais novo para o mais antigo.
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
  strncpy(out.source, "ANA TelemetriaWS", sizeof(out.source) - 1);
  out.valid = true;
  out.lastSuccessMs = millis();
  out.lastError[0] = '\0';
  return true;
}

static bool fetchSingrehData(SingrehData &out, String &errOut, bool strictSelect) {
  const int n = SINGREH_GO_STATION_COUNT;
  if (gSingrehPreferredIndex < 0 || gSingrehPreferredIndex >= n) gSingrehPreferredIndex = 0;

  if (strictSelect) {
    int i = gSingrehPreferredIndex;
    SingrehData candidate = {};
    String e;
    fetchSingrehStationMeta(SINGREH_GO_STATIONS[i], candidate, e);
    if (fetchSingrehSeriesForStation(SINGREH_GO_STATIONS[i], candidate, e)) {
      out = candidate;
      return true;
    }
    candidate.valid = false;
    candidate.lastSuccessMs = 0;
    if (candidate.stationCode[0] == '\0') {
      strncpy(candidate.stationCode, SINGREH_GO_STATIONS[i], sizeof(candidate.stationCode) - 1);
      strncpy(candidate.stationName, "Estacao sem dado", sizeof(candidate.stationName) - 1);
      strncpy(candidate.stationCityUf, "GO", sizeof(candidate.stationCityUf) - 1);
    }
    strncpy(candidate.source, "ANA TelemetriaWS", sizeof(candidate.source) - 1);
    strncpy(candidate.lastError, e.c_str(), sizeof(candidate.lastError) - 1);
    out = candidate;
    return true;
  }

  for (int k = 0; k < n; ++k) {
    int i = (gSingrehPreferredIndex + k) % n;
    SingrehData candidate = {};
    String e;
    if (!fetchSingrehStationMeta(SINGREH_GO_STATIONS[i], candidate, e)) continue;
    if (!fetchSingrehSeriesForStation(SINGREH_GO_STATIONS[i], candidate, e)) continue;
    out = candidate;
    gSingrehPreferredIndex = i;  // fixa no codigo que retornou dado
    return true;
  }
  errOut = "SINGREH: nenhuma estacao GO com dados";
  return false;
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
    recordFailure(FAIL_PARSE, String(symbol) + " parse");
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
  uint32_t lastSingreh = millis() - SINGREH_FETCH_INTERVAL_MS;
  uint32_t lastAstro = millis() - ASTRO_FETCH_INTERVAL_MS;
  uint32_t lastReserv = millis() - RES_FETCH_INTERVAL_MS;
  uint32_t lastSys = 0;
  uint32_t weatherBackoffMs = 3000;  // first tries happen quickly after boot
  uint32_t singrehBackoffMs = 5000;
  uint32_t astroBackoffMs = 4000;
  uint32_t reservBackoffMs = 8000;

  for (;;) {
    uint32_t now = millis();
    connectWifi();
    ensureTimeSynced();

    if (now - lastFetch >= FETCH_INTERVAL_MS) {
      fetchMarketData();
      lastFetch = now;
    }
    if (now - lastSys >= 10000) {
      collectSystemMetrics();
      lastSys = now;
    }
    if (now - lastHist >= HISTORY_FETCH_INTERVAL_MS) {
      refresh24hSeries();
      lastHist = now;
    }
    if (now - lastWeather >= weatherBackoffMs) {
      WeatherData next = {};
      String wErr;
      if (fetchWeatherGoiania(next, wErr) || fetchWeatherWttrGoiania(next, wErr)) {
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
    if ((now - lastSingreh >= singrehBackoffMs) || gSingrehForceRefresh) {
      bool strictSelect = gSingrehStrictSelect;
      gSingrehForceRefresh = false;
      gSingrehStrictSelect = false;
      SingrehData next = {};
      String sErr;
      if (fetchSingrehData(next, sErr, strictSelect)) {
        portENTER_CRITICAL(&gMux);
        gSingreh = next;
        portEXIT_CRITICAL(&gMux);
        singrehBackoffMs = next.valid ? SINGREH_FETCH_INTERVAL_MS : SINGREH_RETRY_FAIL_MS;
      } else {
        portENTER_CRITICAL(&gMux);
        if (sErr.length()) {
          strncpy(gSingreh.lastError, sErr.c_str(), sizeof(gSingreh.lastError) - 1);
          gSingreh.lastError[sizeof(gSingreh.lastError) - 1] = '\0';
        }
        portEXIT_CRITICAL(&gMux);
        singrehBackoffMs = SINGREH_RETRY_FAIL_MS;
      }
      lastSingreh = now;
    }
    if (now - lastAstro >= astroBackoffMs) {
      AstroData next = {};
      String aErr;
      if (fetchAstronomyData(next, aErr)) {
        fetchEventsData(next, aErr);
        portENTER_CRITICAL(&gMux);
        gAstro = next;
        portEXIT_CRITICAL(&gMux);
        astroBackoffMs = ASTRO_FETCH_INTERVAL_MS;
      } else {
        portENTER_CRITICAL(&gMux);
        if (aErr.length()) {
          strncpy(gAstro.lastError, aErr.c_str(), sizeof(gAstro.lastError) - 1);
          gAstro.lastError[sizeof(gAstro.lastError) - 1] = '\0';
        }
        portEXIT_CRITICAL(&gMux);
        astroBackoffMs = ASTRO_RETRY_FAIL_MS;
      }
      lastAstro = now;
    }
    if (now - lastReserv >= reservBackoffMs) {
      String rErr;
      if (fetchReservatoriosData(rErr)) {
        reservBackoffMs = RES_FETCH_INTERVAL_MS;
      } else {
        portENTER_CRITICAL(&gMux);
        if (rErr.length()) {
          strncpy(gReservLastErr, rErr.c_str(), sizeof(gReservLastErr) - 1);
          gReservLastErr[sizeof(gReservLastErr) - 1] = '\0';
        }
        portEXIT_CRITICAL(&gMux);
        reservBackoffMs = RES_RETRY_FAIL_MS;
      }
      lastReserv = now;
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
static Rect singrehNextButtonRect() { return {tft.width() - 82, 0, 82, 24}; }
static Rect singrehMenuHitRect() { return {0, 0, 88, 28}; }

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
    } else if (i == 4) {
      tft.setTextSize(2);
      int w4 = tft.textWidth("SINGREH");
      tft.setCursor(r.x + (r.w - w4) / 2, r.y + (r.h - 16) / 2);
      tft.print("SINGREH");
    } else if (i == 5) {
      tft.setTextSize(2);
      int w5 = tft.textWidth("ASTRO");
      tft.setCursor(r.x + (r.w - w5) / 2, r.y + (r.h - 16) / 2);
      tft.print("ASTRO");
    } else if (i == 6) {
      tft.setTextSize(2);
      int w6 = tft.textWidth("STATUS");
      tft.setCursor(r.x + (r.w - w6) / 2, r.y + (r.h - 16) / 2);
      tft.print("STATUS");
    } else if (i == 7) {
      tft.setTextSize(2);
      int w7 = tft.textWidth("RESERV");
      tft.setCursor(r.x + (r.w - w7) / 2, r.y + (r.h - 16) / 2);
      tft.print("RESERV");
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
  tft.drawFastVLine(tft.width() - 64, 34, 36, COLOR_WEATHER_BORDER);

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
                tft.width() - 86, 16, 2, COLOR_WEATHER_TEXT);
  drawIfChanged(lastWeatherHeroCond, w.condition[0] ? String(w.condition) : String("--"), 14, 54,
                tft.width() - 86, 10, 1, COLOR_WEATHER_DIM);
  drawIfChanged(lastWeatherHeroFeels,
                String("Sens ") + (isnan(w.feelsC) ? "--.-" : String(w.feelsC, 1)) + " C", 14, 64,
                tft.width() - 86, 10, 1, COLOR_WEATHER_DIM);

  int iconCode = 3;
  if (strcmp(w.condition, "Ceu limpo") == 0 || strcmp(w.condition, "Pred. limpo") == 0) iconCode = 0;
  if (strstr(w.condition, "chuva") != nullptr || strstr(w.condition, "Pancadas") != nullptr) iconCode = 80;
  if (iconCode != lastWeatherIconCode) {
    tft.fillRect(tft.width() - 62, 34, 30, 36, COLOR_BG);
    drawWeatherIcon(tft.width() - 47, 50, iconCode);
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

  String moonPhase = (w.moonPhase[0] ? String(w.moonPhase) : String(""));
  int moonIllum = w.moonIllumPct;
  if ((moonPhase.length() == 0 || moonPhase == "--" || moonIllum < 0) && isClockValid()) {
    char phaseTmp[16] = {0};
    int illumTmp = -1;
    calcMoonPhaseNow(time(nullptr), phaseTmp, illumTmp);
    moonPhase = String(phaseTmp);
    moonIllum = illumTmp;
  }
  if (moonPhase.length() == 0) moonPhase = "N/D";

  String line2 = "Sol ";
  line2 += (w.sunrise[0] ? String(w.sunrise) : String("--:--"));
  line2 += "/";
  line2 += (w.sunset[0] ? String(w.sunset) : String("--:--"));
  line2 += "  Lua ";
  line2 += moonPhase;
  line2 += " ";
  if (moonIllum >= 0) {
    line2 += String(moonIllum);
    line2 += "%";
  } else {
    line2 += "N/D";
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

static const uint16_t COLOR_SING_TEXT = COLOR_TEXT;
static const uint16_t COLOR_SING_DIM = COLOR_TEXT_DIM;
static const uint16_t COLOR_SING_BORDER = COLOR_BORDER;

static void drawSingrehLayout() {
  if (singrehLayoutDrawn) return;
  tft.fillScreen(COLOR_BG);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_SING_TEXT, COLOR_BG);
  tft.setCursor(6, 8);
  tft.print("MENU");
  tft.setCursor(52, 8);
  tft.print("SINGREH - GO");
  tft.setTextColor(COLOR_SING_TEXT, COLOR_BG);
  tft.setCursor(tft.width() - 34, 8);
  tft.print("PROX");

  tft.drawRoundRect(8, 28, tft.width() - 16, 56, 8, COLOR_SING_BORDER);   // hero
  tft.drawRoundRect(8, 88, tft.width() - 16, 56, 8, COLOR_SING_BORDER);    // sparkline

  int cw = (tft.width() - 22) / 2;
  tft.drawRoundRect(8, 148, cw, 36, 7, COLOR_SING_BORDER);
  tft.drawRoundRect(8 + cw + 6, 148, cw, 36, 7, COLOR_SING_BORDER);
  tft.drawRoundRect(8, 188, cw, 36, 7, COLOR_SING_BORDER);
  tft.drawRoundRect(8 + cw + 6, 188, cw, 36, 7, COLOR_SING_BORDER);

  tft.fillRect(0, 230, tft.width(), 10, COLOR_BG);
  singrehLayoutDrawn = true;
}

static void drawSingrehSparkline(const SingrehData &s) {
  int x = 12, y = 102, w = tft.width() - 24, h = 34;
  tft.fillRect(x, y, w, h, COLOR_BG);
  tft.drawRect(x, y, w, h, COLOR_SING_BORDER);
  if (s.levelHistCount < 2) {
    tft.setTextColor(COLOR_SING_DIM, COLOR_BG);
    tft.setCursor(x + 4, y + 12);
    tft.print("Sem tendencia");
    return;
  }
  float lo = 1e9f, hi = -1e9f;
  for (int i = 0; i < s.levelHistCount; ++i) {
    float v = s.levelHist[i];
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  if (hi - lo < 0.01f) {
    hi += 0.01f;
    lo -= 0.01f;
  }
  int lx = -1, ly = -1;
  for (int i = 0; i < s.levelHistCount; ++i) {
    float t = (float)i / (float)(s.levelHistCount - 1);
    int px = x + 2 + (int)(t * (w - 4));
    float n = (s.levelHist[i] - lo) / (hi - lo);
    int py = y + h - 2 - (int)(n * (h - 4));
    if (lx >= 0) tft.drawLine(lx, ly, px, py, COLOR_SING_TEXT);
    lx = px;
    ly = py;
  }
}

static void renderSingrehDynamic() {
  if (currentScreen != SCREEN_SINGREH) return;
  drawSingrehLayout();
  SingrehData s = readSingrehSnapshot();

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft.fillRect(x, y, wpx, hpx, COLOR_BG);
    tft.setTextColor(fg, COLOR_BG);
    tft.setTextSize(size);
    tft.setCursor(x, y);
    tft.print(next);
    cache = next;
  };

  struct tm ti;
  if (getLocalTime(&ti, 20) && ti.tm_sec != lastClockSecond) {
    lastClockSecond = ti.tm_sec;
    char clk[32];
    snprintf(clk, sizeof(clk), "%s %02d/%02d %02d:%02d:%02d", weekdayPt(ti.tm_wday), ti.tm_mday,
             ti.tm_mon + 1, ti.tm_hour, ti.tm_min, ti.tm_sec);
    drawIfChanged(lastSingrehHeaderClock, String(clk), 136, 8, 122, 12, 1,
                  COLOR_SING_DIM);
  }

  String trend = (s.trend > 0) ? "Subindo ^" : ((s.trend < 0) ? "Descendo v" : "Estavel ->");
  String hero1 = (s.stationName[0] ? String(s.stationName) : String("Estacao GO"));
  String hero2 = "Nivel " + (isnan(s.levelM) ? String("--.--") : String(s.levelM, 2)) +
                 " m  d=" + (isnan(s.deltaLevelM) ? String("--") : String(s.deltaLevelM, 2));
  String hero3 = trend + "  " + (s.riverName[0] ? String(s.riverName) : String("Rio N/D"));
  drawIfChanged(lastSingrehHero1, hero1, 12, 34, tft.width() - 20, 10, 1, COLOR_SING_TEXT);
  drawIfChanged(lastSingrehHero2, hero2, 12, 49, tft.width() - 20, 12, 1, COLOR_SING_TEXT);
  drawIfChanged(lastSingrehHero3, hero3, 12, 64, tft.width() - 20, 10, 1, COLOR_SING_DIM);

  int cw = (tft.width() - 22) / 2;
  auto drawMetric = [&](int idx, int x, int y, const char *label, const String &val) {
    String full = String(label) + "|" + val;
    if (lastSingrehMetric[idx] == full) return;
    tft.fillRect(x + 4, y + 4, cw - 8, 28, COLOR_BG);
    tft.setTextColor(COLOR_SING_DIM, COLOR_BG);
    tft.setCursor(x + 6, y + 6);
    tft.print(label);
    tft.setTextColor(COLOR_SING_TEXT, COLOR_BG);
    tft.setCursor(x + 6, y + 18);
    tft.print(val);
    lastSingrehMetric[idx] = full;
  };

  drawMetric(0, 8, 148, "Vazao", isnan(s.flowM3s) ? "-- m3/s" : String(s.flowM3s, 1) + " m3/s");
  drawMetric(1, 8 + cw + 6, 148, "Chuva24h", String(s.rain24hMm, 1) + " mm");
  drawMetric(2, 8, 188, "Chuva72h", String(s.rain7dMm, 1) + " mm");
  drawMetric(3, 8 + cw + 6, 188, "Ultima", s.lastDataTime[0] ? String(s.lastDataTime) : String("--"));

  static int lastHistCount = -1;
  static float lastHistTail = NAN;
  float tail = (s.levelHistCount > 0) ? s.levelHist[s.levelHistCount - 1] : NAN;
  if (lastHistCount != s.levelHistCount || tail != lastHistTail) {
    drawSingrehSparkline(s);
    lastHistCount = s.levelHistCount;
    lastHistTail = tail;
  }

  uint32_t ageMin = (s.lastSuccessMs > 0) ? ((millis() - s.lastSuccessMs) / 60000UL) : 9999;
  String footer;
  if (s.valid) {
    footer = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF") + " | " +
             (s.source[0] ? String(s.source) : String("SINGREH")) + " | " + String(ageMin) + " min";
    if (ageMin > 30) footer += " stale";
  } else {
    footer = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF") + " | sem dados";
  }
  if (strlen(s.lastError) > 0) footer = String("Erro: ") + s.lastError;
  if (footer != lastSingrehFooter) {
    tft.fillRect(0, 230, tft.width(), 10, COLOR_BG);
    tft.setTextColor(COLOR_SING_DIM, COLOR_BG);
    tft.setCursor(4, 232);
    tft.print(footer);
    lastSingrehFooter = footer;
  }

  if (singrehCalActive) {
    tft.fillRect(0, 230, tft.width(), 10, COLOR_BG);
    tft.setTextColor(COLOR_SING_TEXT, COLOR_BG);
    tft.setCursor(4, 232);
    if (singrehCalIndex == 0) {
      tft.print("CAL: toque MENU");
    } else if (singrehCalIndex == 1) {
      tft.print("CAL: toque PROX");
    } else {
      tft.print("CAL: finalizada");
    }
  }
}

static const uint16_t COLOR_ASTRO_TEXT = COLOR_TEXT;
static const uint16_t COLOR_ASTRO_DIM = COLOR_TEXT_DIM;
static const uint16_t COLOR_ASTRO_BORDER = COLOR_BORDER;

static void drawAstroLayout() {
  if (astroLayoutDrawn) return;
  tft.fillScreen(COLOR_BG);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_ASTRO_TEXT, COLOR_BG);
  tft.setCursor(6, 8);
  tft.print("MENU");
  tft.setCursor(52, 8);
  tft.print("Astronomico - Goiania");

  tft.drawRoundRect(8, 28, tft.width() - 16, 40, 8, COLOR_ASTRO_BORDER);    // lua
  tft.drawRoundRect(8, 72, tft.width() - 16, 24, 7, COLOR_ASTRO_BORDER);     // sol
  tft.drawRoundRect(8, 100, tft.width() - 16, 44, 7, COLOR_ASTRO_BORDER);    // crepusculos
  tft.drawRoundRect(8, 148, tft.width() - 16, 36, 7, COLOR_ASTRO_BORDER);    // planetas
  tft.drawRoundRect(8, 188, tft.width() - 16, 40, 7, COLOR_ASTRO_BORDER);    // eventos
  tft.fillRect(0, 230, tft.width(), 10, COLOR_BG);
  astroLayoutDrawn = true;
}

static void renderAstroDynamic() {
  if (currentScreen != SCREEN_ASTRO) return;
  drawAstroLayout();
  AstroData a = readAstroSnapshot();

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft.fillRect(x, y, wpx, hpx, COLOR_BG);
    tft.setTextColor(fg, COLOR_BG);
    tft.setTextSize(size);
    tft.setCursor(x, y);
    tft.print(next);
    cache = next;
  };

  struct tm ti;
  if (getLocalTime(&ti, 20) && ti.tm_sec != lastClockSecond) {
    lastClockSecond = ti.tm_sec;
    char clk[32];
    snprintf(clk, sizeof(clk), "%s %02d/%02d %02d:%02d:%02d", weekdayPt(ti.tm_wday), ti.tm_mday,
             ti.tm_mon + 1, ti.tm_hour, ti.tm_min, ti.tm_sec);
    drawIfChanged(lastAstroClock, String(clk), 190, 8, 126, 10, 1, COLOR_ASTRO_DIM);
  }

  String moon1 = String("Lua: ") + (a.moonPhase[0] ? String(a.moonPhase) : String("--"));
  String moon2 = String("Ilum ") + (a.moonIllumPct >= 0 ? String(a.moonIllumPct) : String(-1)) +
                 "%  Idade " + (isnan(a.moonAgeDays) ? String("--") : String(a.moonAgeDays, 1)) + "d";
  if (a.moonIllumPct < 0) moon2 = "Ilum --%  Idade --";
  drawIfChanged(lastAstroMoon1, moon1, 12, 34, tft.width() - 24, 10, 1, COLOR_ASTRO_TEXT);
  drawIfChanged(lastAstroMoon2, moon2, 12, 48, tft.width() - 24, 10, 1, COLOR_ASTRO_DIM);

  String sol = String("Sol ") + (a.sunrise[0] ? String(a.sunrise) : String("--:--")) + " / " +
               (a.sunset[0] ? String(a.sunset) : String("--:--")) + "  Dia " +
               (a.dayLength[0] ? String(a.dayLength) : String("--:--:--"));
  drawIfChanged(lastAstroSun, sol, 12, 79, tft.width() - 24, 10, 1, COLOR_ASTRO_TEXT);

  String tw1 = String("Civil ") + (a.civilBegin[0] ? String(a.civilBegin) : String("--:--")) + " - " +
               (a.civilEnd[0] ? String(a.civilEnd) : String("--:--"));
  String tw2 = String("Nautico ") + (a.nautBegin[0] ? String(a.nautBegin) : String("--:--")) + " - " +
               (a.nautEnd[0] ? String(a.nautEnd) : String("--:--"));
  String tw3 = String("Astron. ") + (a.astroBegin[0] ? String(a.astroBegin) : String("--:--")) + " - " +
               (a.astroEnd[0] ? String(a.astroEnd) : String("--:--"));
  drawIfChanged(lastAstroTw1, tw1, 12, 106, tft.width() - 24, 10, 1, COLOR_ASTRO_DIM);
  drawIfChanged(lastAstroTw2, tw2, 12, 118, tft.width() - 24, 10, 1, COLOR_ASTRO_DIM);
  drawIfChanged(lastAstroTw3, tw3, 12, 130, tft.width() - 24, 10, 1, COLOR_ASTRO_DIM);

  const char *pName[5] = {"Me", "Ve", "Ma", "Ju", "Sa"};
  for (int i = 0; i < 5; ++i) {
    String line = String(pName[i]) + ":" + (a.planetStatus[i][0] ? String(a.planetStatus[i]) : String("OFF"));
    int x = 12 + (i % 3) * 102;
    int y = (i < 3) ? 154 : 166;
    drawIfChanged(lastAstroPlanet[i], line, x, y, 98, 10, 1, COLOR_ASTRO_TEXT);
  }

  for (int i = 0; i < 3; ++i) {
    String ev = "--/-- --";
    if (i < a.eventCount && a.eventDate[i][0] && a.eventTitle[i][0]) {
      ev = String(a.eventDate[i]) + " " + String(a.eventTitle[i]);
    }
    drawIfChanged(lastAstroEvent[i], ev, 12, 194 + i * 10, tft.width() - 24, 10, 1, COLOR_ASTRO_TEXT);
  }

  uint32_t ageMin = (a.lastSuccessMs > 0) ? ((millis() - a.lastSuccessMs) / 60000UL) : 9999;
  String footer;
  if (a.valid) {
    footer = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF") + " | ASTRO " +
             String(ageMin) + " min";
    if (ageMin > 720) footer += " stale";
  } else {
    footer = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF") + " | sem dados";
  }
  if (strlen(a.lastError) > 0) footer = String("Erro: ") + a.lastError;
  if (footer != lastAstroFooter) {
    tft.fillRect(0, 230, tft.width(), 10, COLOR_BG);
    tft.setTextColor(COLOR_ASTRO_DIM, COLOR_BG);
    tft.setCursor(4, 232);
    tft.print(footer);
    lastAstroFooter = footer;
  }
}

static const uint16_t COLOR_STATUS_TEXT = COLOR_TEXT;
static const uint16_t COLOR_STATUS_DIM = COLOR_TEXT_DIM;
static const uint16_t COLOR_STATUS_BORDER = COLOR_BORDER;

static String formatUptime(uint32_t ms) {
  uint32_t s = ms / 1000UL;
  uint32_t d = s / 86400UL;
  s %= 86400UL;
  uint32_t h = s / 3600UL;
  s %= 3600UL;
  uint32_t m = s / 60UL;
  s %= 60UL;
  char out[24];
  snprintf(out, sizeof(out), "%lu %02lu:%02lu:%02lu", (unsigned long)d, (unsigned long)h,
           (unsigned long)m, (unsigned long)s);
  return String(out);
}

static int wifiLevelBars(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -65) return 3;
  if (rssi >= -75) return 2;
  if (rssi >= -85) return 1;
  return 0;
}

static void drawStatusScreenFull() {
  if (statusLayoutDrawn) return;
  tft.fillScreen(COLOR_BG);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_STATUS_TEXT, COLOR_BG);
  tft.setCursor(6, 8);
  tft.print("MENU  STATUS ESP32");
  tft.drawFastHLine(0, 20, tft.width(), COLOR_STATUS_BORDER);
  tft.setCursor(4, 112);
  tft.print("APIs:");
  tft.drawFastHLine(0, 224, tft.width(), COLOR_STATUS_BORDER);
  statusLayoutDrawn = true;
}

static void renderStatusScreenPartial() {
  if (currentScreen != SCREEN_STATUS) return;
  drawStatusScreenFull();
  SystemMetrics s = readSystemSnapshot();

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft.fillRect(x, y, wpx, hpx, COLOR_BG);
    tft.setTextColor(fg, COLOR_BG);
    tft.setTextSize(size);
    tft.setCursor(x, y);
    tft.print(next);
    cache = next;
  };

  int bars = wifiLevelBars(s.rssi);
  String l1 = String("WIFI  : ") + (s.wifiStatus == WL_CONNECTED ? "OK " : "OFF") + " RSSI " +
              String(s.rssi) + "dBm [" + String(bars) + "/4]";
  String l2 = String("SSID  : ") + String(s.ssid);
  String l3 = String("IP    : ") + String(s.ip) + " GW " + String(s.gw);
  String l4 = String("DNS   : ") + String(s.dns);
  String l5 = String("UP    : ") + formatUptime(millis()) + "  BOOT " + String(s.bootCount);
  String l6 = String("RESET : ") + String(s.resetReason);
  String l7 = String("HEAP  : ") + String(s.freeHeap / 1024) + "k free  " + String(s.minFreeHeap / 1024) +
              "k min";
  String l8 = String("MEM   : ") + String(s.heapSize / 1024) + "k heap  " + String(s.largestBlock / 1024) +
              "k block";
  String l9 = String("CPU   : ") + String(s.cpuMhz) + "MHz";
  if (s.tempSupported) l9 += "  TEMP " + String(s.cpuTempC, 1) + "C";
  String l10 = String("FLASH : ") + String(s.flashSize / (1024 * 1024)) + "M  SKETCH " +
               String(s.sketchSize / 1024) + "k";
  if (s.psramSize > 0) {
    l10 += "  PSRAM " + String(s.psramFree / 1024) + "/" + String(s.psramSize / 1024) + "k";
  }

  drawIfChanged(lastStatusHeader, l1, 4, 24, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusWifi, l2, 4, 34, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusMem, l3, 4, 44, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusSys, l4, 4, 54, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusUptime, l5, 4, 64, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusStorage, l6, 4, 74, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusFooter, l7, 4, 84, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusLine8, l8, 4, 94, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusLine9, l9, 4, 104, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  drawIfChanged(lastStatusLine10, l10, 4, 114, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);

  ApiEndpointId show[5] = {API_AWESOME, API_YAHOO, API_OPEN_METEO, API_SINGREH, API_ONS};
  for (int i = 0; i < 5; ++i) {
    ApiMetric m = readApiMetric(show[i]);
    uint32_t okAge = (m.lastOkMs > 0) ? ((millis() - m.lastOkMs) / 1000UL) : 9999;
    String line = String(endpointShortName(show[i])) + " L" + String(m.lastLatencyMs) + "ms H" +
                  String(m.lastHttpCode) + " OK-" + String(okAge) + "s F" + String(m.failCount);
    drawIfChanged(lastStatusApi[i], line, 4, 124 + i * 10, tft.width() - 8, 9, 1, COLOR_STATUS_TEXT);
  }

  FailureSource fsrc;
  char fdet[80];
  uint32_t fms;
  uint32_t okMs;
  portENTER_CRITICAL(&gMux);
  fsrc = gLastFailureSource;
  strncpy(fdet, gLastFailureDetail, sizeof(fdet) - 1);
  fdet[sizeof(fdet) - 1] = '\0';
  fms = gLastFailureMs;
  okMs = gLastAnyApiOkMs;
  portEXIT_CRITICAL(&gMux);

  String footer;
  bool recovered = (fsrc != FAIL_NONE && okMs > 0 && okMs >= fms);
  if (fsrc == FAIL_NONE || recovered) {
    footer = "Falha: nenhuma";
    if (recovered) footer += " (recuperado)";
  } else {
    uint32_t age = (fms > 0) ? ((millis() - fms) / 1000UL) : 0;
    footer = String("Falha ") + failureSourceName(fsrc) + " " + String(fdet) + " ha " + String(age) + "s";
  }
  drawIfChanged(lastStatusFail, footer, 4, 230, tft.width() - 8, 9, 1, COLOR_STATUS_DIM);
}

static const uint16_t COLOR_RES_TEXT = COLOR_TEXT;
static const uint16_t COLOR_RES_DIM = COLOR_TEXT_DIM;
static const uint16_t COLOR_RES_BORDER = COLOR_BORDER;

static const char *trendArrow(int t) {
  if (t > 0) return "^";
  if (t < 0) return "v";
  return "->";
}

static void drawReservatoriosFull() {
  if (reservLayoutDrawn) return;
  tft.fillScreen(COLOR_BG);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_RES_TEXT, COLOR_BG);
  tft.setCursor(4, 8);
  tft.print("MENU  RESERVATORIOS-GO");
  tft.drawFastHLine(0, 20, tft.width(), COLOR_RES_BORDER);
  tft.drawFastHLine(0, 46, tft.width(), COLOR_RES_BORDER);
  tft.drawFastHLine(0, 224, tft.width(), COLOR_RES_BORDER);
  reservLayoutDrawn = true;
}

static void renderReservatoriosFull() { drawReservatoriosFull(); }

static void renderReservatoriosPartial() {
  if (currentScreen != SCREEN_RESERVATORIOS) return;
  drawReservatoriosFull();

  ReservatorioItem items[8];
  int n = 0;
  uint32_t okMs = 0;
  String err;
  readReservSnapshot(items, n, okMs, err);

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft.fillRect(x, y, wpx, hpx, COLOR_BG);
    tft.setTextColor(fg, COLOR_BG);
    tft.setTextSize(size);
    tft.setCursor(x, y);
    tft.print(next);
    cache = next;
  };

  int ok = 0, warn = 0, crit = 0, c = 0;
  float sum = 0.0f;
  for (int i = 0; i < n; ++i) {
    if (!items[i].valid) continue;
    float v = (!isnan(items[i].volumeUtilPct) && items[i].volumeUtilPct > 0.0f) ? items[i].volumeUtilPct : NAN;
    if (isnan(v)) continue;
    sum += v;
    c++;
    if (v >= 60.0f)
      ok++;
    else if (v >= 30.0f)
      warn++;
    else
      crit++;
  }
  float media = (c > 0) ? (sum / c) : NAN;
  uint32_t ageMin = (okMs > 0) ? ((millis() - okMs) / 60000UL) : 9999;
  String hero = String("Media: ") + (isnan(media) ? String("--") : String(media, 1)) +
                "%  OK:" + String(ok) + " A:" + String(warn) + " C:" + String(crit) +
                "  upd " + String(ageMin) + "m";
  drawIfChanged(lastReservHero, hero, 4, 30, tft.width() - 8, 12, 1, COLOR_RES_TEXT);

  int line = 0;
  for (int i = 0; i < n && line < 8; ++i) {
    if (!items[i].valid) continue;
    String metric;
    if (!isnan(items[i].volumeUtilPct) && items[i].volumeUtilPct > 0.0f)
      metric = String(items[i].volumeUtilPct, 1) + "%";
    else if (!isnan(items[i].nivelM) && items[i].nivelM > 0.0f)
      metric = String(items[i].nivelM, 2) + "m";
    else
      metric = "--";

    String s = String(items[i].nome) + " " + metric + " " + trendArrow(items[i].trend) + " d" +
               String(items[i].delta, 2) + " " + items[i].lastDate;
    drawIfChanged(lastReservLine[line], s, 4, 52 + line * 20, tft.width() - 8, 9, 1, COLOR_RES_TEXT);

    String s2 = String("  ") + items[i].supplyStatus + " | " + items[i].source;
    drawIfChanged(lastReservLine2[line], s2, 4, 62 + line * 20, tft.width() - 8, 9, 1, COLOR_RES_DIM);
    line++;
  }
  for (int i = line; i < 8; ++i) {
    String empty = "";
    drawIfChanged(lastReservLine[i], empty, 4, 52 + i * 20, tft.width() - 8, 9, 1, COLOR_RES_TEXT);
    drawIfChanged(lastReservLine2[i], empty, 4, 62 + i * 20, tft.width() - 8, 9, 1, COLOR_RES_DIM);
  }

  String hdr = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF");
  drawIfChanged(lastReservHeader, hdr, 220, 8, 96, 10, 1, COLOR_RES_DIM);

  String footer = String("Fonte: ONS/ANA | ");
  if (err.length()) {
    footer += err;
  } else {
    footer += "ultima falha: nenhuma";
  }
  drawIfChanged(lastReservFooter, footer, 4, 230, tft.width() - 8, 9, 1, COLOR_RES_DIM);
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

static void switchToSingreh() {
  currentScreen = SCREEN_SINGREH;
  singrehLayoutDrawn = false;
  lastClockSecond = -1;
  lastSingrehHeaderClock = "";
  lastSingrehHero1 = "";
  lastSingrehHero2 = "";
  lastSingrehHero3 = "";
  for (int i = 0; i < 6; ++i) lastSingrehMetric[i] = "";
  lastSingrehFooter = "";
  if (forceSingrehCalOnNextOpen) {
    singrehCalActive = true;
    singrehCalIndex = 0;
    forceSingrehCalOnNextOpen = false;
  }
  drawSingrehLayout();
  renderSingrehDynamic();
}

static void switchToAstro() {
  currentScreen = SCREEN_ASTRO;
  astroLayoutDrawn = false;
  lastClockSecond = -1;
  lastAstroClock = "";
  lastAstroMoon1 = "";
  lastAstroMoon2 = "";
  lastAstroSun = "";
  lastAstroTw1 = "";
  lastAstroTw2 = "";
  lastAstroTw3 = "";
  for (int i = 0; i < 5; ++i) {
    lastAstroPlanet[i] = "";
    lastAstroEvent[i] = "";
  }
  lastAstroFooter = "";
  drawAstroLayout();
  renderAstroDynamic();
}

static void switchToStatus() {
  currentScreen = SCREEN_STATUS;
  statusLayoutDrawn = false;
  lastClockSecond = -1;
  lastStatusHeader = "";
  lastStatusUptime = "";
  lastStatusWifi = "";
  lastStatusMem = "";
  lastStatusSys = "";
  lastStatusStorage = "";
  for (int i = 0; i < 5; ++i) lastStatusApi[i] = "";
  lastStatusFooter = "";
  lastStatusLine8 = "";
  lastStatusLine9 = "";
  lastStatusLine10 = "";
  lastStatusFail = "";
  drawStatusScreenFull();
  renderStatusScreenPartial();
}

static void switchToReservatorios() {
  currentScreen = SCREEN_RESERVATORIOS;
  reservLayoutDrawn = false;
  lastReservHeader = "";
  lastReservHero = "";
  for (int i = 0; i < 8; ++i) {
    lastReservLine[i] = "";
    lastReservLine2[i] = "";
  }
  lastReservFooter = "";
  drawReservatoriosFull();
  renderReservatoriosPartial();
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
    if (bestCard == 4) switchToSingreh();
    if (bestCard == 5) switchToAstro();
    if (bestCard == 6) switchToStatus();
    if (bestCard == 7) switchToReservatorios();
    return;
  }
}

static void handleWeatherTouch(int x, int y) {
  if (isNearTouchPoint(x, y, menuTouchX[0], menuTouchY[0], 36) || pointInRect(x, y, menuButtonRect())) {
    switchToMenu();
    return;
  }
}

static void handleAstroTouch(int x, int y) {
  if (isNearTouchPoint(x, y, menuTouchX[0], menuTouchY[0], 36) ||
      pointInRect(x, y, menuButtonRect())) {
    switchToMenu();
    return;
  }
}

static void handleStatusTouch(int x, int y) {
  if (isNearTouchPoint(x, y, menuTouchX[0], menuTouchY[0], 36) ||
      pointInRect(x, y, menuButtonRect())) {
    switchToMenu();
    return;
  }
}

static void handleReservTouch(int x, int y) {
  if (isNearTouchPoint(x, y, menuTouchX[0], menuTouchY[0], 36) ||
      pointInRect(x, y, menuButtonRect())) {
    switchToMenu();
    return;
  }
}

static void handleSingrehTouch(int x, int y) {
  if (singrehCalActive) {
    if (singrehCalIndex < SINGREH_TOUCH_COUNT) {
      singrehTouchX[singrehCalIndex] = x;
      singrehTouchY[singrehCalIndex] = y;
      singrehCalIndex++;
      if (singrehCalIndex >= SINGREH_TOUCH_COUNT) {
        singrehCalActive = false;
        saveCalibrationToNvs();
        lastSingrehFooter = "";
      }
    }
    return;
  }

  bool hitMenu = pointInRect(x, y, singrehMenuHitRect()) ||
                 isNearTouchPoint(x, y, singrehTouchX[0], singrehTouchY[0], 56);
  if (hitMenu) {
    switchToMenu();
    return;
  }

  bool hitNext = isNearTouchPoint(x, y, singrehTouchX[1], singrehTouchY[1], 56) ||
                 pointInRect(x, y, singrehNextButtonRect());
  if (!hitNext) {
    // fallback: qualquer toque fora de MENU avanca
    hitNext = true;
  }

  gSingrehPreferredIndex = (gSingrehPreferredIndex + 1) % SINGREH_GO_STATION_COUNT;
  gSingrehStrictSelect = true;
  portENTER_CRITICAL(&gMux);
  strncpy(gSingreh.lastError, "SINGREH: atualizando estacao...", sizeof(gSingreh.lastError) - 1);
  gSingreh.lastError[sizeof(gSingreh.lastError) - 1] = '\0';
  portEXIT_CRITICAL(&gMux);
  lastSingrehFooter = "";
  gSingrehForceRefresh = true;
  renderSingrehDynamic();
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
    } else if (touchStartScreen == SCREEN_SINGREH) {
      handleSingrehTouch((int)touchStartX, (int)touchStartY);
    } else if (touchStartScreen == SCREEN_ASTRO) {
      handleAstroTouch((int)touchStartX, (int)touchStartY);
    } else if (touchStartScreen == SCREEN_STATUS) {
      handleStatusTouch((int)touchStartX, (int)touchStartY);
    } else if (touchStartScreen == SCREEN_RESERVATORIOS) {
      handleReservTouch((int)touchStartX, (int)touchStartY);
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
  for (int i = 0; i < SINGREH_TOUCH_COUNT; ++i) {
    singrehTouchX[i] = -1;
    singrehTouchY[i] = -1;
  }

  bool loaded = loadCalibrationFromNvs();
  calibrationIndex = CHART_COUNT;  // calibracao de cards travada

  prefs.begin("sys", false);
  uint32_t bootCount = prefs.getUInt("boot_count", 0);
  bootCount++;
  prefs.putUInt("boot_count", bootCount);
  prefs.end();

  gSys.bootCount = bootCount;
  strncpy(gSys.resetReason, resetReasonName(esp_reset_reason()), sizeof(gSys.resetReason) - 1);
  gSys.resetReason[sizeof(gSys.resetReason) - 1] = '\0';
  gSys.bootMs = millis();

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
  if (singrehTouchX[0] < 0 || singrehTouchY[0] < 0) {
    Rect r = menuButtonRect();
    singrehTouchX[0] = r.x + r.w / 2;
    singrehTouchY[0] = r.y + r.h / 2;
  }
  if (singrehTouchX[1] < 0 || singrehTouchY[1] < 0) {
    Rect r = singrehNextButtonRect();
    singrehTouchX[1] = r.x + r.w / 2;
    singrehTouchY[1] = r.y + r.h / 2;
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
  singrehCalActive = false;
  singrehCalIndex = SINGREH_TOUCH_COUNT;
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
  if (currentScreen == SCREEN_SINGREH && now - lastUiRenderMs >= 500) {
    renderSingrehDynamic();
    lastUiRenderMs = now;
  }
  if (currentScreen == SCREEN_ASTRO && now - lastUiRenderMs >= 1000) {
    renderAstroDynamic();
    lastUiRenderMs = now;
  }
  if (currentScreen == SCREEN_STATUS && now - lastUiRenderMs >= 1000) {
    renderStatusScreenPartial();
    lastUiRenderMs = now;
  }
  if (currentScreen == SCREEN_RESERVATORIOS && now - lastUiRenderMs >= 1000) {
    renderReservatoriosPartial();
    lastUiRenderMs = now;
  }

  delay(10);
}

