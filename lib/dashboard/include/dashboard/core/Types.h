#pragma once

#include <Arduino.h>
#include <WiFi.h>

namespace dashboard {

enum ScreenMode {
  SCREEN_MENU = 0,
  SCREEN_FINANCE = 1,
  SCREEN_CHART = 2,
  SCREEN_WEATHER = 3,
  SCREEN_SETTINGS = 4,
  SCREEN_TOUCHCAL = 5,
  SCREEN_TOUCHTEST = 6,
  SCREEN_SINGREH = 7,
  SCREEN_ASTRO = 8,
  SCREEN_STATUS = 9,
  SCREEN_RESERVATORIOS = 10,
  SCREEN_WIFI = 11,
  SCREEN_WIFIPASS = 12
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
  int trend;  // -1,0,+1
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

}  // namespace dashboard

