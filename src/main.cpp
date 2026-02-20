#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

TFT_eSPI tft = TFT_eSPI();

static const int PIN_TFT_BL = 21;
static const int PIN_TOUCH_CS = 33;
static const int PIN_SD_CS = 5;

static const char *WIFI_SSID = "visitantes";
static const char *WIFI_PASS = "12345678";

static const uint32_t FETCH_INTERVAL_MS = 10000;
static const uint32_t STATUS_REFRESH_MS = 1000;

static uint32_t lastFetchMs = 0;
static uint32_t lastStatusRenderMs = 0;
static uint32_t lastSuccessMs = 0;

static float btcUsd = NAN;
static float btcBrl = NAN;
static float usdBrl = NAN;
static float ibov = NAN;
static float sp500 = NAN;
static float vix = NAN;
static float gold = NAN;

static String statusMsg = "Inicializando...";

COLOR_BG = TFT_BLACK;

// Cards pretos (iguais ao fundo)
COLOR_CARD = TFT_BLACK;
COLOR_CARD_HERO = TFT_BLACK;

// Fonte azul
COLOR_TEXT = TFT_BLUE;

// “Dim” azul mais escuro (para labels/bordas)
COLOR_TEXT_DIM = tft.color565(0, 80, 180);

// Status também em azul (você pediu fonte azul)
COLOR_STATUS_OK = TFT_BLUE;
COLOR_STATUS_WARN = TFT_BLUE;

static void enableBacklight() {
  pinMode(PIN_TFT_BL, OUTPUT);
  digitalWrite(PIN_TFT_BL, HIGH);
}

static void disableOtherSpiDevices() {
  pinMode(PIN_TOUCH_CS, OUTPUT);
  digitalWrite(PIN_TOUCH_CS, HIGH);
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
}

static String fmt2(float v) {
  if (isnan(v)) return "--";
  return String(v, 2);
}

static String fmt1(float v) {
  if (isnan(v)) return "--";
  return String(v, 1);
}

static String fmt4(float v) {
  if (isnan(v)) return "--";
  return String(v, 4);
}

static String fmt0(float v) {
  if (isnan(v)) return "--";
  return String(v, 0);
}

static void connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return;

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  statusMsg = "Conectando WiFi...";
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(300);
  }

  if (WiFi.status() == WL_CONNECTED) {
    statusMsg = "WiFi conectado";
  } else {
    statusMsg = "Falha no WiFi";
  }
}

static bool httpGet(const char *url, String &payload, String &errOut) {
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  if (!http.begin(client, url)) {
    errOut = "HTTP begin falhou";
    return false;
  }

  http.setUserAgent("ESP32-TFT-Market/1.2");
  http.setTimeout(8000);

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

static bool fetchFxAndBtc(float &outUsdBrl, float &outBtcUsd, String &errOut) {
  String payload;
  if (!httpGet("https://economia.awesomeapi.com.br/json/last/USD-BRL,BTC-USD",
               payload, errOut)) {
    errOut = "FX: " + errOut;
    return false;
  }

  DynamicJsonDocument doc(4096);
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    errOut = "FX parse";
    return false;
  }

  const char *usdBid = doc["USDBRL"]["bid"] | "";
  const char *btcBid = doc["BTCUSD"]["bid"] | "";
  outUsdBrl = String(usdBid).toFloat();
  outBtcUsd = String(btcBid).toFloat();

  if (outUsdBrl <= 0.0f || outBtcUsd <= 0.0f) {
    errOut = "FX invalido";
    return false;
  }
  return true;
}

static bool fetchIndices(float &outIbov, float &outSp500, float &outVix,
                         float &outGold, String &errOut) {
  String payload;
  if (!httpGet(
          "https://query1.finance.yahoo.com/v7/finance/spark?symbols=%5EBVSP,%5EGSPC,%5EVIX,GC%3DF&range=1d&interval=1d",
          payload, errOut)) {
    errOut = "IDX: " + errOut;
    return false;
  }

  DynamicJsonDocument doc(12288);
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    errOut = "IDX parse";
    return false;
  }

  outIbov = NAN;
  outSp500 = NAN;
  outVix = NAN;
  outGold = NAN;

  JsonArray result = doc["spark"]["result"].as<JsonArray>();
  for (JsonObject item : result) {
    const char *symbol = item["symbol"] | "";
    float price = item["response"][0]["meta"]["regularMarketPrice"] | NAN;
    if (strcmp(symbol, "^BVSP") == 0) outIbov = price;
    if (strcmp(symbol, "^GSPC") == 0) outSp500 = price;
    if (strcmp(symbol, "^VIX") == 0) outVix = price;
    if (strcmp(symbol, "GC=F") == 0) outGold = price;
  }

  if (isnan(outIbov) || isnan(outSp500) || isnan(outVix) || isnan(outGold)) {
    errOut = "IDX incompleto";
    return false;
  }
  return true;
}

static bool fetchMarketData() {
  connectWifi();
  if (WiFi.status() != WL_CONNECTED) return false;

  float fUsdBrl = NAN;
  float fBtcUsd = NAN;
  float fIbov = NAN;
  float fSp500 = NAN;
  float fVix = NAN;
  float fGold = NAN;
  String err;

  if (!fetchFxAndBtc(fUsdBrl, fBtcUsd, err)) {
    statusMsg = err;
    return false;
  }

  if (!fetchIndices(fIbov, fSp500, fVix, fGold, err)) {
    statusMsg = err;
    return false;
  }

  usdBrl = fUsdBrl;
  btcUsd = fBtcUsd;
  btcBrl = btcUsd * usdBrl;
  ibov = fIbov;
  sp500 = fSp500;
  vix = fVix;
  gold = fGold;

  lastSuccessMs = millis();
  statusMsg = "Atualizado";
  return true;
}

static void drawHeader() {
  int w = tft.width();
  tft.fillRect(0, 0, w, 24, COLOR_CARD_HERO);
  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextColor(COLOR_TEXT, COLOR_CARD_HERO);
  tft.setCursor(8, 8);
  tft.print("Finance Dashboard");

  tft.setCursor(w - 70, 8);
  tft.print("WiFi:");
  tft.print(WiFi.status() == WL_CONNECTED ? "OK" : "OFF");
}

static void drawCard(int x, int y, int w, int h, const char *label,
                     const String &value, bool hero) {
  uint16_t bg = hero ? COLOR_CARD_HERO : COLOR_CARD;
  tft.fillRoundRect(x, y, w, h, 8, bg);
  tft.drawRoundRect(x, y, w, h, 8, COLOR_TEXT_DIM);

  tft.setTextFont(1);
  tft.setTextColor(COLOR_TEXT_DIM, bg);
  tft.setTextSize(1);
  tft.setCursor(x + 8, y + 6);
  tft.print(label);

  tft.setTextColor(COLOR_TEXT, bg);
  tft.setTextSize(hero ? 2 : 1);
  tft.setCursor(x + 8, y + (hero ? 22 : 22));
  tft.print(value);
}

static void drawStatusBar() {
  int w = tft.width();
  int h = tft.height();
  int y = h - 18;
  tft.fillRect(0, y, w, 18, COLOR_BG);

  bool stale = (lastSuccessMs == 0) || (millis() - lastSuccessMs > 30000);
  uint16_t c = stale ? COLOR_STATUS_WARN : COLOR_STATUS_OK;

  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextColor(c, COLOR_BG);
  tft.setCursor(6, y + 5);
  tft.print("Status: ");
  tft.print(statusMsg);

  tft.setTextColor(COLOR_TEXT_DIM, COLOR_BG);
  tft.setCursor(tft.width() - 110, y + 5);
  if (lastSuccessMs == 0) {
    tft.print("sem dados");
  } else {
    uint32_t age = (millis() - lastSuccessMs) / 1000;
    tft.print("ha ");
    tft.print(age);
    tft.print("s");
  }
}

static void renderDashboard() {
  int w = tft.width();
  tft.fillScreen(COLOR_BG);
  drawHeader();

  // Hero card
  drawCard(8, 28, w - 16, 52, "BTC/USD", "$ " + fmt2(btcUsd), true);

  // 2-column grid (3 rows)
  int cardY = 86;
  int cardH = 40;
  int gap = 6;
  int leftX = 8;
  int rightX = (w / 2) + 3;
  int cardW = (w - 8 - 8 - 6) / 2;

  drawCard(leftX, cardY, cardW, cardH, "BTC/BRL", "R$ " + fmt2(btcBrl), false);
  drawCard(rightX, cardY, cardW, cardH, "USD/BRL", fmt4(usdBrl), false);

  cardY += cardH + gap;
  drawCard(leftX, cardY, cardW, cardH, "IBOV", fmt0(ibov), false);
  drawCard(rightX, cardY, cardW, cardH, "S&P 500", fmt1(sp500), false);

  cardY += cardH + gap;
  drawCard(leftX, cardY, cardW, cardH, "VIX", fmt2(vix), false);
  drawCard(rightX, cardY, cardW, cardH, "OURO", "$ " + fmt1(gold), false);

  drawStatusBar();
}

void setup() {
  delay(150);
  enableBacklight();
  disableOtherSpiDevices();

  tft.init();
  tft.setRotation(1);

  COLOR_BG = TFT_BLACK;
  COLOR_CARD = tft.color565(5, 18, 40);
  COLOR_CARD_HERO = tft.color565(8, 26, 56);
  COLOR_TEXT = tft.color565(70, 165, 255);
  COLOR_TEXT_DIM = tft.color565(110, 150, 200);
  COLOR_STATUS_OK = tft.color565(60, 190, 110);
  COLOR_STATUS_WARN = tft.color565(255, 190, 60);

  renderDashboard();
  fetchMarketData();
  renderDashboard();

  lastFetchMs = millis();
  lastStatusRenderMs = millis();
}

void loop() {
  uint32_t now = millis();

  if (now - lastFetchMs >= FETCH_INTERVAL_MS) {
    fetchMarketData();
    renderDashboard();
    lastFetchMs = now;
    lastStatusRenderMs = now;
  }

  if (now - lastStatusRenderMs >= STATUS_REFRESH_MS) {
    drawStatusBar();
    lastStatusRenderMs = now;
  }

  if (WiFi.status() != WL_CONNECTED && (now - lastFetchMs > 3000)) {
    connectWifi();
  }

  delay(20);
}
