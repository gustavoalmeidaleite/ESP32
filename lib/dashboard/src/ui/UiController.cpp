#include "dashboard/ui/UiController.h"

#include <WiFi.h>
#include <ctype.h>
#include <time.h>

#include "dashboard/core/Log.h"
#include "dashboard/domain/MoonCalc.h"
#include "dashboard/domain/TimeUtils.h"

#include "freertos/task.h"

namespace dashboard::ui {

using dashboard::Rect;

static String fmt2(float v) { return isnan(v) ? "--" : String(v, 2); }
static String fmt1(float v) { return isnan(v) ? "--" : String(v, 1); }
static String fmt4(float v) { return isnan(v) ? "--" : String(v, 4); }
static String fmt0(float v) { return isnan(v) ? "--" : String(v, 0); }

static const char *assetShort(dashboard::ChartAsset a) {
  switch (a) {
    case dashboard::CHART_BTC_USD:
      return "BTC/USD";
    case dashboard::CHART_BTC_BRL:
      return "BTC/BRL";
    case dashboard::CHART_USD_BRL:
      return "USD/BRL";
    case dashboard::CHART_IBOV:
      return "IBOV";
    case dashboard::CHART_SP500:
      return "S&P 500";
    case dashboard::CHART_VIX:
      return "VIX";
    case dashboard::CHART_GOLD:
      return "OURO";
    default:
      return "?";
  }
}

static const char *assetChartTitle(dashboard::ChartAsset a) {
  switch (a) {
    case dashboard::CHART_BTC_USD:
      return "BTC/USD - 24h";
    case dashboard::CHART_BTC_BRL:
      return "BTC/BRL - 24h";
    case dashboard::CHART_USD_BRL:
      return "USD/BRL - 24h";
    case dashboard::CHART_IBOV:
      return "IBOV - 24h";
    case dashboard::CHART_SP500:
      return "S&P 500 - 24h";
    case dashboard::CHART_VIX:
      return "VIX - 24h";
    case dashboard::CHART_GOLD:
      return "OURO - 24h";
    default:
      return "Grafico - 24h";
  }
}

static const char *endpointShortName(dashboard::ApiEndpointId id) {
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

static const char *failureSourceName(dashboard::FailureSource s) {
  switch (s) {
    case dashboard::FAIL_WIFI:
      return "WIFI";
    case dashboard::FAIL_DNS:
      return "DNS";
    case dashboard::FAIL_HTTP:
      return "HTTP";
    case dashboard::FAIL_PARSE:
      return "PARSE";
    case dashboard::FAIL_TIMEOUT:
      return "TIMEOUT";
    default:
      return "NONE";
  }
}

static const char *windDirectionPt(float deg) {
  if (isnan(deg)) return "--";
  static const char *dirs[] = {"N", "NE", "L", "SE", "S", "SO", "O", "NO"};
  int idx = (int)round(deg / 45.0f) % 8;
  if (idx < 0) idx += 8;
  return dirs[idx];
}

bool UiController::pointInRect(int x, int y, const Rect &r) {
  return (x >= r.x && x <= (r.x + r.w) && y >= r.y && y <= (r.y + r.h));
}

bool UiController::pointInRectPad(int x, int y, const Rect &r, int padPx) {
  return (x >= (r.x - padPx) && x <= (r.x + r.w + padPx) && y >= (r.y - padPx) &&
          y <= (r.y + r.h + padPx));
}

Rect UiController::heroCardRect() { return {8, 28, tft_.width() - 16, 52}; }

Rect UiController::gridCardRect(int col, int row) {
  int w = tft_.width();
  int cardY = 86 + row * (40 + 6);
  int leftX = 8;
  int rightX = (w / 2) + 3;
  int cardW = (w - 8 - 8 - 6) / 2;
  return {(col == 0) ? leftX : rightX, cardY, cardW, 40};
}

Rect UiController::dashboardCardRectByIndex(int idx1to7) {
  if (idx1to7 <= 1) return heroCardRect();
  int n = idx1to7 - 2;  // 0..5
  int row = n / 2;
  int col = n % 2;
  return gridCardRect(col, row);
}

Rect UiController::menuButtonRect() { return {0, 0, 46, 24}; }

Rect UiController::singrehNextButtonRect() { return {tft_.width() - 82, 0, 82, 24}; }

Rect UiController::singrehMenuHitRect() { return {0, 0, 88, 28}; }

void UiController::drawGearIcon(TFT_eSPI &tft, int cx, int cy, uint16_t fg, uint16_t bg) {
  const int r = 7;
  tft.drawCircle(cx, cy, r, fg);
  tft.drawCircle(cx, cy, r - 1, fg);

  static const int8_t dx[8] = {0, 5, 7, 5, 0, -5, -7, -5};
  static const int8_t dy[8] = {-7, -5, 0, 5, 7, 5, 0, -5};
  for (int i = 0; i < 8; ++i) tft.fillRect(cx + dx[i] - 1, cy + dy[i] - 1, 3, 3, fg);

  tft.fillCircle(cx, cy, 3, bg);
  tft.drawCircle(cx, cy, 3, fg);
}

void UiController::begin() {
  tft_.init();
  tft_.setRotation(1);
  tft_.invertDisplay(true);

  touch_.begin();
  touch_.loadMapFromNvs(tft_.width(), tft_.height());

  // Força recalibração se o usuário mantiver o dedo pressionado durante o boot.
  bool forceTouchCal = false;
  {
    int hits = 0, samples = 0;
    uint32_t t0 = millis();
    while (millis() - t0 < 900) {
      uint16_t rx = 0, ry = 0;
      if (touch_.readRaw(rx, ry)) hits++;
      samples++;
      vTaskDelay(pdMS_TO_TICKS(60));
    }
    if (samples > 0 && hits >= (samples * 3) / 4) forceTouchCal = true;
  }

  touchCalibrateWizard(forceTouchCal);

  // Reset caches
  for (int i = 0; i < dashboard::CHART_COUNT; ++i) {
    lastCardValue_[i] = "";
    lastCardLow_[i] = "";
    lastCardHigh_[i] = "";
  }

  currentScreen_ = dashboard::SCREEN_MENU;
  switchToMenu();
  lastUiRenderMs_ = millis();
}

void UiController::loop() {
  // Lazy redraws
  if (currentScreen_ == dashboard::SCREEN_SETTINGS && !settingsDrawn_) drawSettingsScreen();
  if (currentScreen_ == dashboard::SCREEN_TOUCHTEST && !touchTestDrawn_) drawTouchTestScreen();
  if (currentScreen_ == dashboard::SCREEN_WIFI && !wifiDrawn_) drawWifiScreen();
  if (currentScreen_ == dashboard::SCREEN_WIFIPASS && !wifiPassDrawn_) drawWifiPassScreen();

  handleTouchInput();
  wifiLoop();

  uint32_t now = millis();
  if (currentScreen_ == dashboard::SCREEN_TOUCHTEST && (now - lastTouchTestRenderMs_ >= 90)) {
    renderTouchTestDynamic();
    lastTouchTestRenderMs_ = now;
  }

  if (now - lastUiRenderMs_ < kUiRefreshMs) return;
  lastUiRenderMs_ = now;

  if (currentScreen_ == dashboard::SCREEN_FINANCE) {
    renderValuesOnly();
  } else if (currentScreen_ == dashboard::SCREEN_WEATHER) {
    renderWeatherDynamic();
  } else if (currentScreen_ == dashboard::SCREEN_SINGREH) {
    renderSingrehDynamic();
  } else if (currentScreen_ == dashboard::SCREEN_ASTRO) {
    renderAstroDynamic();
  } else if (currentScreen_ == dashboard::SCREEN_STATUS) {
    renderStatusScreenPartial();
  } else if (currentScreen_ == dashboard::SCREEN_RESERVATORIOS) {
    renderReservatoriosPartial();
  }
}

void UiController::sendCommand(dashboard::CommandType type, int32_t arg) {
  if (!commandQueue_) return;
  dashboard::AppCommand cmd;
  cmd.type = type;
  cmd.arg = arg;
  xQueueSend(commandQueue_, &cmd, 0);
}

// -------- screen switching --------
void UiController::switchToMenu() {
  if (portal_.active()) portal_.stop();
  wifiWizardActive_ = false;
  currentScreen_ = dashboard::SCREEN_MENU;
  menuDrawn_ = false;
  drawMenuScreen();
}

void UiController::switchToFinanceHome() {
  currentScreen_ = dashboard::SCREEN_FINANCE;
  financeLayoutDrawn_ = false;
  financeCacheValid_ = false;
  drawFinanceLayout();
  renderValuesOnly();
}

void UiController::switchToChart() {
  currentScreen_ = dashboard::SCREEN_CHART;
  renderChartScreen();
}

void UiController::switchToWeather() {
  currentScreen_ = dashboard::SCREEN_WEATHER;
  weatherLayoutDrawn_ = false;
  lastClockSecond_ = -1;
  lastWeatherFooter_ = "";
  lastWeatherClock_ = "";
  lastWeatherHeroTemp_ = "";
  lastWeatherHeroCond_ = "";
  lastWeatherHeroFeels_ = "";
  for (int i = 0; i < 6; ++i) lastWeatherMetric_[i] = "";
  lastWeatherLine1_ = "";
  lastWeatherLine2_ = "";
  lastWeatherIconCode_ = -1;
  drawWeatherLayout();
  renderWeatherDynamic();
}

void UiController::switchToSingreh() {
  currentScreen_ = dashboard::SCREEN_SINGREH;
  singrehLayoutDrawn_ = false;
  lastClockSecond_ = -1;
  lastSingrehHeaderClock_ = "";
  lastSingrehHero1_ = "";
  lastSingrehHero2_ = "";
  lastSingrehHero3_ = "";
  for (int i = 0; i < 6; ++i) lastSingrehMetric_[i] = "";
  lastSingrehFooter_ = "";
  drawSingrehLayout();
  renderSingrehDynamic();
}

void UiController::switchToAstro() {
  currentScreen_ = dashboard::SCREEN_ASTRO;
  astroLayoutDrawn_ = false;
  lastClockSecond_ = -1;
  lastAstroClock_ = "";
  lastAstroMoon1_ = "";
  lastAstroMoon2_ = "";
  lastAstroSun_ = "";
  lastAstroTw1_ = "";
  lastAstroTw2_ = "";
  lastAstroTw3_ = "";
  for (int i = 0; i < 5; ++i) {
    lastAstroPlanet_[i] = "";
    lastAstroEvent_[i] = "";
  }
  lastAstroFooter_ = "";
  drawAstroLayout();
  renderAstroDynamic();
}

void UiController::switchToStatus() {
  currentScreen_ = dashboard::SCREEN_STATUS;
  statusLayoutDrawn_ = false;
  lastClockSecond_ = -1;
  lastStatusHeader_ = "";
  lastStatusUptime_ = "";
  lastStatusWifi_ = "";
  lastStatusMem_ = "";
  lastStatusSys_ = "";
  lastStatusStorage_ = "";
  for (int i = 0; i < 5; ++i) lastStatusApi_[i] = "";
  lastStatusFooter_ = "";
  lastStatusLine8_ = "";
  lastStatusLine9_ = "";
  lastStatusLine10_ = "";
  lastStatusFail_ = "";
  drawStatusScreenFull();
  renderStatusScreenPartial();
}

void UiController::switchToReservatorios() {
  currentScreen_ = dashboard::SCREEN_RESERVATORIOS;
  reservLayoutDrawn_ = false;
  lastReservHeader_ = "";
  lastReservHero_ = "";
  for (int i = 0; i < 8; ++i) {
    lastReservLine_[i] = "";
    lastReservLine2_[i] = "";
  }
  lastReservFooter_ = "";
  drawReservatoriosFull();
  renderReservatoriosPartial();
}

void UiController::switchToSettings() {
  currentScreen_ = dashboard::SCREEN_SETTINGS;
  wifiWizardActive_ = false;
  settingsDrawn_ = false;
  drawSettingsScreen();
}

void UiController::switchToTouchTest() {
  currentScreen_ = dashboard::SCREEN_TOUCHTEST;
  touchTestDrawn_ = false;
  lastTouchTestRenderMs_ = 0;
  drawTouchTestScreen();
  renderTouchTestDynamic();
}

void UiController::switchToWifi() {
  if (portal_.active()) portal_.stop();
  wifiWizardActive_ = true;
  currentScreen_ = dashboard::SCREEN_WIFI;
  wifiDrawn_ = false;
  wifiScanPage_ = 0;
  wifiSelectedIndex_ = -1;
  wifiSelectedSsid_ = "";
  wifiPassInput_ = "";
  wifiKbShift_ = false;
  wifiKbSymbols_ = false;
  wifiUiMsg_ = "";
  wifiUiMsgMs_ = 0;
  wifiConnecting_ = false;
  startWifiScan(true);
  drawWifiScreen();
}

void UiController::switchToWifiPass(int scanIndex) {
  if (scanIndex < 0) return;
  wifiWizardActive_ = true;
  currentScreen_ = dashboard::SCREEN_WIFIPASS;
  wifiPassDrawn_ = false;
  wifiSelectedIndex_ = scanIndex;
  wifiSelectedSsid_ = WiFi.SSID(scanIndex);
  wifiSelectedEnc_ = WiFi.encryptionType(scanIndex);
  WiFi.scanDelete();
  wifiScanCount_ = -1;

  dashboard::AppConfig cfg = config_.get();
  if (cfg.wifiSsid == wifiSelectedSsid_) wifiPassInput_ = cfg.wifiPass;

  wifiKbShift_ = false;
  wifiKbSymbols_ = false;
  wifiUiMsg_ = "";
  wifiUiMsgMs_ = 0;
  wifiConnecting_ = false;
  drawWifiPassScreen();
}

// -------- touch --------
bool UiController::readTouchPoint(uint16_t &x, uint16_t &y) {
  return touch_.readPoint(x, y, tft_.width(), tft_.height());
}

void UiController::handleTouchInput() {
  uint16_t tx = 0, ty = 0;
  bool down = readTouchPoint(tx, ty);
  uint32_t now = millis();

  if (down && !touchWasDown_) {
    touchStartX_ = tx;
    touchStartY_ = ty;
    touchLastX_ = tx;
    touchLastY_ = ty;
    touchStartMs_ = now;
    touchStartScreen_ = currentScreen_;
    touchTapCandidate_ = true;
    touchActionLocked_ = false;
  }

  if (down && touchTapCandidate_) {
    touchLastX_ = tx;
    touchLastY_ = ty;
    int dx = (int)tx - (int)touchStartX_;
    int dy = (int)ty - (int)touchStartY_;
    if ((dx * dx + dy * dy) > (14 * 14)) touchTapCandidate_ = false;
  }

  if (down && !touchActionLocked_ && touchTapCandidate_ && (now - touchStartMs_ >= kTouchMinPressMs) &&
      (now - lastTouchEventMs_ > kTouchDebounceMs)) {
    touchActionLocked_ = true;
    lastTouchEventMs_ = now;

    if (touchStartScreen_ == dashboard::SCREEN_MENU) {
      handleMenuTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_FINANCE) {
      handleHomeTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_SETTINGS) {
      handleSettingsTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_WIFI) {
      handleWifiTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_WIFIPASS) {
      handleWifiPassTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_TOUCHTEST) {
      handleTouchTestTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_WEATHER) {
      handleWeatherTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_SINGREH) {
      handleSingrehTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_ASTRO) {
      handleAstroTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_STATUS) {
      handleStatusTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_RESERVATORIOS) {
      handleReservTouch((int)touchLastX_, (int)touchLastY_);
    } else if (touchStartScreen_ == dashboard::SCREEN_CHART) {
      switchToFinanceHome();
    }
  }

  if (!down && touchWasDown_) {
    touchTapCandidate_ = false;
    touchActionLocked_ = false;
  }

  touchWasDown_ = down;
}

void UiController::touchDrawCrosshair(int x, int y) {
  tft_.drawCircle(x, y, 12, kColorText);
  tft_.drawLine(x - 14, y, x + 14, y, kColorText);
  tft_.drawLine(x, y - 14, x, y + 14, kColorText);
}

bool UiController::touchCaptureCalibrationPoint(int sx, int sy, uint16_t &outRx, uint16_t &outRy) {
  uint32_t t0 = millis();
  while (millis() - t0 < 20000) {
    uint16_t rx = 0, ry = 0;
    if (touch_.readRaw(rx, ry)) {
      const int N = 24;
      uint16_t xs[N];
      uint16_t ys[N];
      int n = 0;
      uint32_t tPress = millis();
      while (millis() - tPress < 900 && n < N) {
        if (touch_.readRaw(rx, ry)) {
          xs[n] = rx;
          ys[n] = ry;
          n++;
        }
        vTaskDelay(pdMS_TO_TICKS(12));
      }
      if (n < 6) return false;

      for (int i = 1; i < n; ++i) {
        uint16_t kx = xs[i], ky = ys[i];
        int j = i - 1;
        while (j >= 0 && xs[j] > kx) {
          xs[j + 1] = xs[j];
          --j;
        }
        xs[j + 1] = kx;
        j = i - 1;
        while (j >= 0 && ys[j] > ky) {
          ys[j + 1] = ys[j];
          --j;
        }
        ys[j + 1] = ky;
      }
      int trim = n / 5;  // 20%
      int lo = trim;
      int hi = n - trim;
      uint32_t sumX = 0, sumY = 0;
      for (int i = lo; i < hi; ++i) {
        sumX += xs[i];
        sumY += ys[i];
      }
      outRx = (uint16_t)(sumX / (uint32_t)(hi - lo));
      outRy = (uint16_t)(sumY / (uint32_t)(hi - lo));

      tft_.fillCircle(sx, sy, 4, kColorText);

      while (touch_.readRaw(rx, ry)) vTaskDelay(pdMS_TO_TICKS(20));
      vTaskDelay(pdMS_TO_TICKS(120));
      return true;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return false;
}

void UiController::touchCalibrateWizard(bool force) {
  if (!force && touch_.hasValidMap()) return;

  dashboard::ScreenMode returnScreen = currentScreen_;
  if (portal_.active()) portal_.stop();
  touch_.clearMap();
  currentScreen_ = dashboard::SCREEN_TOUCHCAL;
  settingsDrawn_ = false;

  for (;;) {
    int w = tft_.width();
    int h = tft_.height();
    int m = 18;

    int sx[4] = {m, w - 1 - m, m, w - 1 - m};
    int sy[4] = {m, m, h - 1 - m, h - 1 - m};
    uint16_t rx[4] = {0}, ry[4] = {0};

    tft_.fillScreen(kColorBg);
    tft_.setTextSize(1);
    tft_.setTextColor(kColorText, kColorBg);
    tft_.setCursor(8, 8);
    tft_.print("Calibrar touch");
    tft_.setCursor(8, 22);
    tft_.print("Toque nos alvos (1/4..4/4)");

    bool ok = true;
    for (int i = 0; i < 4; ++i) {
      touchDrawCrosshair(sx[i], sy[i]);
      tft_.fillRect(0, 230, w, 10, kColorBg);
      tft_.setCursor(8, 230);
      tft_.print("Alvo ");
      tft_.print(i + 1);
      tft_.print("/4");

      if (!touchCaptureCalibrationPoint(sx[i], sy[i], rx[i], ry[i])) {
        ok = false;
        break;
      }
    }
    if (!ok) continue;

    dashboard::hal::TouchMap candidate = touch_.map();
    uint16_t triRx[3] = {rx[0], rx[1], rx[2]};
    uint16_t triRy[3] = {ry[0], ry[1], ry[2]};
    int triSx[3] = {sx[0], sx[1], sx[2]};
    int triSy[3] = {sy[0], sy[1], sy[2]};
    if (!dashboard::hal::TouchController::computeMap3pt(triRx, triRy, triSx, triSy, w, h, candidate)) continue;

    uint16_t vx = 0, vy = 0;
    if (!dashboard::hal::TouchController::applyMap(candidate, rx[3], ry[3], vx, vy, w, h)) continue;
    int dx = (int)vx - sx[3];
    int dy = (int)vy - sy[3];
    int err2 = dx * dx + dy * dy;
    if (err2 > (35 * 35)) {
      tft_.fillRect(0, 210, w, 30, kColorBg);
      tft_.setCursor(8, 212);
      tft_.print("Erro alto. Refazendo...");
      vTaskDelay(pdMS_TO_TICKS(900));
      continue;
    }

    touch_.setMap(candidate);
    touch_.saveMapToNvs(w, h);

    tft_.fillRect(0, 210, w, 30, kColorBg);
    tft_.setCursor(8, 212);
    tft_.print("OK! Touch calibrado.");
    vTaskDelay(pdMS_TO_TICKS(800));
    break;
  }

  if (returnScreen == dashboard::SCREEN_SETTINGS)
    switchToSettings();
  else
    switchToMenu();
}

// -------- menu --------
void UiController::drawMenuScreen() {
  if (menuDrawn_) return;
  tft_.fillScreen(kColorBg);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(8, 8);
  tft_.print("Dashboards");

  Rect titleRect = dashboardCardRectByIndex(1);
  tft_.fillRoundRect(titleRect.x, titleRect.y, titleRect.w, titleRect.h, 8, kColorCard);
  tft_.drawRoundRect(titleRect.x, titleRect.y, titleRect.w, titleRect.h, 8, kColorBorder);
  tft_.setTextColor(kColorText, kColorCard);
  tft_.setTextSize(2);
  const char *title = "Feito com ChatGPT";
  int titleW = tft_.textWidth(title);
  const int gearW = 16;
  const int gap = 6;
  int groupW = titleW + gap + gearW;
  int startX = titleRect.x + (titleRect.w - groupW) / 2;
  int textY = titleRect.y + (titleRect.h - 16) / 2;
  tft_.setCursor(startX, textY);
  tft_.print(title);
  int gearCx = startX + titleW + gap + (gearW / 2);
  int gearCy = titleRect.y + (titleRect.h / 2);
  drawGearIcon(tft_, gearCx, gearCy, kColorText, kColorCard);
  tft_.setTextSize(1);

  for (int i = 2; i <= 7; ++i) {
    Rect r = dashboardCardRectByIndex(i);
    tft_.fillRoundRect(r.x, r.y, r.w, r.h, 8, kColorCard);
    tft_.drawRoundRect(r.x, r.y, r.w, r.h, 8, kColorBorder);
    tft_.setTextColor(kColorText, kColorCard);
    tft_.setTextSize(2);
    if (i == 2) {
      int w2 = tft_.textWidth("Financas");
      tft_.setCursor(r.x + (r.w - w2) / 2, r.y + (r.h - 16) / 2);
      tft_.print("Financas");
    } else if (i == 3) {
      int w3 = tft_.textWidth("Clima");
      tft_.setCursor(r.x + (r.w - w3) / 2, r.y + (r.h - 16) / 2);
      tft_.print("Clima");
    } else if (i == 4) {
      int w4 = tft_.textWidth("SINGREH");
      tft_.setCursor(r.x + (r.w - w4) / 2, r.y + (r.h - 16) / 2);
      tft_.print("SINGREH");
    } else if (i == 5) {
      int w5 = tft_.textWidth("ASTRO");
      tft_.setCursor(r.x + (r.w - w5) / 2, r.y + (r.h - 16) / 2);
      tft_.print("ASTRO");
    } else if (i == 6) {
      int w6 = tft_.textWidth("STATUS");
      tft_.setCursor(r.x + (r.w - w6) / 2, r.y + (r.h - 16) / 2);
      tft_.print("STATUS");
    } else if (i == 7) {
      int w7 = tft_.textWidth("RESERV");
      tft_.setCursor(r.x + (r.w - w7) / 2, r.y + (r.h - 16) / 2);
      tft_.print("RESERV");
    }
    tft_.setTextSize(1);
  }

  menuDrawn_ = true;
}

void UiController::handleMenuTouch(int x, int y) {
  Rect titleRect = dashboardCardRectByIndex(1);
  Rect financeRect = dashboardCardRectByIndex(2);
  Rect weatherRect = dashboardCardRectByIndex(3);
  Rect singrehRect = dashboardCardRectByIndex(4);
  Rect astroRect = dashboardCardRectByIndex(5);
  Rect statusRect = dashboardCardRectByIndex(6);
  Rect reservRect = dashboardCardRectByIndex(7);

  if (pointInRectPad(x, y, titleRect, 8)) {
    switchToSettings();
    return;
  }
  if (pointInRectPad(x, y, financeRect, 6)) {
    switchToFinanceHome();
    return;
  }
  if (pointInRectPad(x, y, weatherRect, 6)) {
    switchToWeather();
    return;
  }
  if (pointInRectPad(x, y, singrehRect, 6)) {
    switchToSingreh();
    return;
  }
  if (pointInRectPad(x, y, astroRect, 6)) {
    switchToAstro();
    return;
  }
  if (pointInRectPad(x, y, statusRect, 6)) {
    switchToStatus();
    return;
  }
  if (pointInRectPad(x, y, reservRect, 6)) {
    switchToReservatorios();
    return;
  }
}

// -------- settings --------
void UiController::drawSettingsScreen() {
  if (settingsDrawn_) return;
  int w = tft_.width();
  tft_.fillScreen(kColorBg);

  // Header
  tft_.fillRect(0, 0, w, 24, kColorCardHero);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorTextDim, kColorCardHero);
  tft_.setCursor(6, 8);
  tft_.print("MENU");
  tft_.setTextColor(kColorText, kColorCardHero);
  tft_.setCursor(56, 8);
  tft_.print("Configuracao");

  Rect btnPortal = {8, 32, w - 16, 30};
  Rect btnWifi = {8, 66, w - 16, 30};
  Rect btnTouch = {8, 100, w - 16, 30};
  int halfW = (w - 16 - 6) / 2;
  Rect btnClear = {8, 134, halfW, 30};
  Rect btnTest = {8 + halfW + 6, 134, halfW, 30};
  Rect info = {8, 168, w - 16, 62};

  if (portal_.active()) {
    tft_.fillRoundRect(btnPortal.x, btnPortal.y, btnPortal.w, btnPortal.h, 10, kColorText);
    tft_.drawRoundRect(btnPortal.x, btnPortal.y, btnPortal.w, btnPortal.h, 10, kColorText);
    tft_.setTextColor(kColorBg, kColorText);
  } else {
    tft_.fillRoundRect(btnPortal.x, btnPortal.y, btnPortal.w, btnPortal.h, 10, kColorCard);
    tft_.drawRoundRect(btnPortal.x, btnPortal.y, btnPortal.w, btnPortal.h, 10, kColorBorder);
    tft_.setTextColor(kColorText, kColorCard);
  }
  tft_.setTextSize(2);
  const char *portalLabel = portal_.active() ? "PORTAL ATIVO" : "ABRIR PORTAL";
  int pW = tft_.textWidth(portalLabel);
  tft_.setCursor(btnPortal.x + (btnPortal.w - pW) / 2, btnPortal.y + (btnPortal.h - 16) / 2);
  tft_.print(portalLabel);

  tft_.fillRoundRect(btnWifi.x, btnWifi.y, btnWifi.w, btnWifi.h, 10, kColorCard);
  tft_.drawRoundRect(btnWifi.x, btnWifi.y, btnWifi.w, btnWifi.h, 10, kColorBorder);
  tft_.setTextColor(kColorText, kColorCard);
  const char *wifiLabel = "REDES WIFI";
  int wW = tft_.textWidth(wifiLabel);
  tft_.setCursor(btnWifi.x + (btnWifi.w - wW) / 2, btnWifi.y + (btnWifi.h - 16) / 2);
  tft_.print(wifiLabel);

  tft_.fillRoundRect(btnTouch.x, btnTouch.y, btnTouch.w, btnTouch.h, 10, kColorCard);
  tft_.drawRoundRect(btnTouch.x, btnTouch.y, btnTouch.w, btnTouch.h, 10, kColorBorder);
  tft_.setTextColor(kColorText, kColorCard);
  const char *touchLabel = touch_.hasValidMap() ? "RECALIBRAR TOUCH" : "CALIBRAR TOUCH";
  int tW = tft_.textWidth(touchLabel);
  tft_.setCursor(btnTouch.x + (btnTouch.w - tW) / 2, btnTouch.y + (btnTouch.h - 16) / 2);
  tft_.print(touchLabel);

  tft_.fillRoundRect(btnClear.x, btnClear.y, btnClear.w, btnClear.h, 10, kColorCard);
  tft_.drawRoundRect(btnClear.x, btnClear.y, btnClear.w, btnClear.h, 10, kColorBorder);
  tft_.setTextColor(kColorText, kColorCard);
  const char *clearLabel = "APAGAR WIFI";
  int cW = tft_.textWidth(clearLabel);
  tft_.setCursor(btnClear.x + (btnClear.w - cW) / 2, btnClear.y + (btnClear.h - 16) / 2);
  tft_.print(clearLabel);

  tft_.fillRoundRect(btnTest.x, btnTest.y, btnTest.w, btnTest.h, 10, kColorCard);
  tft_.drawRoundRect(btnTest.x, btnTest.y, btnTest.w, btnTest.h, 10, kColorBorder);
  tft_.setTextColor(kColorText, kColorCard);
  const char *testLabel = "TESTE TOUCH";
  int ttW = tft_.textWidth(testLabel);
  tft_.setCursor(btnTest.x + (btnTest.w - ttW) / 2, btnTest.y + (btnTest.h - 16) / 2);
  tft_.print(testLabel);
  tft_.setTextSize(1);

  tft_.fillRoundRect(info.x, info.y, info.w, info.h, 10, kColorCard);
  tft_.drawRoundRect(info.x, info.y, info.w, info.h, 10, kColorBorder);
  tft_.setTextColor(kColorText, kColorCard);

  int x0 = info.x + 8;
  int y0 = info.y + 10;
  dashboard::AppConfig cfg = config_.get();
  if (portal_.active()) {
    tft_.setCursor(x0, y0);
    tft_.print("AP: ");
    tft_.print(portal_.apSsid());
    tft_.setCursor(x0, y0 + 14);
    tft_.print("Senha: ");
    tft_.print(portal_.apPass());
    tft_.setCursor(x0, y0 + 28);
    tft_.print("IP: ");
    tft_.print(portal_.apIp().toString());
    tft_.setCursor(x0, y0 + 42);
    tft_.print("Touch: ");
    tft_.print(touch_.hasValidMap() ? "OK" : "NAO CAL.");
  } else {
    tft_.setCursor(x0, y0);
    tft_.print("WiFi: ");
    tft_.print((WiFi.status() == WL_CONNECTED) ? "OK" : "OFF");
    if (WiFi.status() == WL_CONNECTED) {
      tft_.print(" ");
      tft_.print(WiFi.localIP().toString());
    }

    tft_.setCursor(x0, y0 + 14);
    tft_.print("SSID: ");
    String ssid = cfg.wifiSsid.length() ? cfg.wifiSsid : WiFi.SSID();
    if (!ssid.length()) ssid = "(nao definido)";
    if (ssid.length() > 26) ssid = ssid.substring(0, 26);
    tft_.print(ssid);

    tft_.setCursor(x0, y0 + 28);
    tft_.print("Clima: ");
    String city = cfg.weatherCity.length() ? cfg.weatherCity : "Goiania";
    if (city.length() > 22) city = city.substring(0, 22);
    tft_.print(city);
    tft_.print(" ");
    tft_.print(String(cfg.weatherLat, 2));
    tft_.print(",");
    tft_.print(String(cfg.weatherLon, 2));

    tft_.setCursor(x0, y0 + 42);
    tft_.print("Touch: ");
    tft_.print(touch_.hasValidMap() ? "OK" : "NAO CAL.");
  }

  settingsDrawn_ = true;
}

void UiController::handleSettingsTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToMenu();
    return;
  }

  int w = tft_.width();
  Rect btnPortal = {8, 32, w - 16, 30};
  Rect btnWifi = {8, 66, w - 16, 30};
  Rect btnTouch = {8, 100, w - 16, 30};
  int halfW = (w - 16 - 6) / 2;
  Rect btnClear = {8, 134, halfW, 30};
  Rect btnTest = {8 + halfW + 6, 134, halfW, 30};

  if (pointInRectPad(x, y, btnPortal, 6)) {
    if (portal_.active())
      portal_.stop();
    else
      portal_.start();
    settingsDrawn_ = false;
    drawSettingsScreen();
    return;
  }
  if (pointInRectPad(x, y, btnWifi, 6)) {
    switchToWifi();
    return;
  }
  if (pointInRectPad(x, y, btnTouch, 6)) {
    touchCalibrateWizard(true);
    return;
  }
  if (pointInRectPad(x, y, btnTest, 6)) {
    switchToTouchTest();
    return;
  }
  if (pointInRectPad(x, y, btnClear, 6)) {
    config_.clearWifi();
    if (config_.consumeEraseWifiFlag()) {
      WiFi.mode(WIFI_STA);
      WiFi.disconnect(false, true);
    }
    sendCommand(dashboard::CommandType::WifiConfigChanged);
    settingsDrawn_ = false;
    drawSettingsScreen();
    return;
  }
}

// -------- finance --------
static dashboard::ChartAsset cardToAssetRectOrder(int col, int row) {
  if (row == 0 && col == 0) return dashboard::CHART_BTC_BRL;
  if (row == 0 && col == 1) return dashboard::CHART_USD_BRL;
  if (row == 1 && col == 0) return dashboard::CHART_IBOV;
  if (row == 1 && col == 1) return dashboard::CHART_SP500;
  if (row == 2 && col == 0) return dashboard::CHART_VIX;
  return dashboard::CHART_GOLD;
}

static bool getSeriesMinMax(dashboard::DataStore &store, dashboard::ChartAsset asset, float &outMin,
                            float &outMax) {
  float local[24];
  int n = 0;
  store.copySeries(asset, local, 24, n);
  if (n < 2) return false;

  float minV = 1e12f;
  float maxV = -1e12f;
  for (int i = 0; i < n; ++i) {
    float v = local[i];
    if (isnan(v)) continue;
    if (v < minV) minV = v;
    if (v > maxV) maxV = v;
  }
  if (minV > maxV) return false;
  outMin = minV;
  outMax = maxV;
  return true;
}

static String fmtMinMax(dashboard::ChartAsset a, float v) {
  if (isnan(v)) return "--";
  switch (a) {
    case dashboard::CHART_BTC_USD:
    case dashboard::CHART_BTC_BRL:
    case dashboard::CHART_IBOV:
      return String(v, 0);
    case dashboard::CHART_USD_BRL:
      return String(v, 4);
    case dashboard::CHART_SP500:
    case dashboard::CHART_GOLD:
      return String(v, 1);
    case dashboard::CHART_VIX:
      return String(v, 2);
    default:
      return String(v, 2);
  }
}

static void minMaxText(dashboard::DataStore &store, dashboard::ChartAsset a, String &low, String &high) {
  float lo = NAN, hi = NAN;
  if (!getSeriesMinMax(store, a, lo, hi)) {
    low = "L:--";
    high = "H:--";
    return;
  }
  low = "L:" + fmtMinMax(a, lo);
  high = "H:" + fmtMinMax(a, hi);
}

static void drawFinanceCardTemplate(TFT_eSPI &tft, const Rect &r, uint16_t bg, const char *label,
                                    uint16_t border, uint16_t textDim) {
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, border);
  tft.setTextSize(1);
  tft.setTextColor(textDim, bg);
  tft.setCursor(r.x + 8, r.y + 6);
  tft.print(label);
}

void UiController::drawFinanceLayout() {
  if (financeLayoutDrawn_) return;
  tft_.fillScreen(kColorBg);

  int w = tft_.width();
  tft_.fillRect(0, 0, w, 24, kColorCardHero);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorTextDim, kColorCardHero);
  tft_.setCursor(6, 8);
  tft_.print("MENU");
  tft_.setTextColor(kColorText, kColorCardHero);
  tft_.setCursor(48, 8);
  tft_.print("Finance Dashboard");

  int wifi = (WiFi.status() == WL_CONNECTED) ? 1 : 0;
  tft_.setCursor(w - 64, 8);
  tft_.print("WiFi:");
  tft_.print(wifi ? "OK" : "OFF");
  lastHeaderWifiState_ = wifi;

  drawFinanceCardTemplate(tft_, heroCardRect(), kColorCardHero, "BTC/USD", kColorBorder, kColorTextDim);
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 2; ++col) {
      Rect r = gridCardRect(col, row);
      dashboard::ChartAsset a = cardToAssetRectOrder(col, row);
      drawFinanceCardTemplate(tft_, r, kColorCard, assetShort(a), kColorBorder, kColorTextDim);
    }
  }

  financeLayoutDrawn_ = true;
}

static void drawCardDynamic(TFT_eSPI &tft, const Rect &r, uint16_t bg, uint16_t colorText, uint16_t colorTextDim,
                            const String &value, const String &low, const String &high, bool hero) {
  tft.fillRect(r.x + 8, r.y + 20, r.w - 16, r.h - 24, bg);

  tft.setTextColor(colorText, bg);
  tft.setTextSize(hero ? 2 : 1);
  tft.setCursor(r.x + 8, r.y + 22);
  tft.print(value);

  tft.setTextSize(1);
  tft.setTextColor(colorTextDim, bg);
  int rx = r.x + r.w - 8;
  int yTop = r.y + 6;
  tft.setCursor(rx - tft.textWidth(high), yTop);
  tft.print(high);
  tft.setCursor(rx - tft.textWidth(low), yTop + 9);
  tft.print(low);
}

static void updateFinanceHeaderWifi(TFT_eSPI &tft, int &cacheState, uint16_t bg, uint16_t text) {
  int wifi = (WiFi.status() == WL_CONNECTED) ? 1 : 0;
  if (wifi == cacheState) return;
  int w = tft.width();
  tft.fillRect(w - 64, 6, 62, 14, bg);
  tft.setTextSize(1);
  tft.setTextColor(text, bg);
  tft.setCursor(w - 64, 8);
  tft.print("WiFi:");
  tft.print(wifi ? "OK" : "OFF");
  cacheState = wifi;
}

void UiController::renderValuesOnly() {
  if (currentScreen_ != dashboard::SCREEN_FINANCE) return;
  dashboard::MarketData d = store_.market();

  auto renderAsset = [&](dashboard::ChartAsset a, const Rect &r, const String &v, bool hero) {
    String low, high;
    minMaxText(store_, a, low, high);
    bool changed = !financeCacheValid_ || lastCardValue_[(int)a] != v || lastCardLow_[(int)a] != low ||
                   lastCardHigh_[(int)a] != high;
    if (changed) {
      uint16_t bg = hero ? kColorCardHero : kColorCard;
      drawCardDynamic(tft_, r, bg, kColorText, kColorTextDim, v, low, high, hero);
      lastCardValue_[(int)a] = v;
      lastCardLow_[(int)a] = low;
      lastCardHigh_[(int)a] = high;
    }
  };

  renderAsset(dashboard::CHART_BTC_USD, heroCardRect(), "$ " + fmt2(d.btcUsd), true);
  renderAsset(dashboard::CHART_BTC_BRL, gridCardRect(0, 0), "R$ " + fmt2(d.btcBrl), false);
  renderAsset(dashboard::CHART_USD_BRL, gridCardRect(1, 0), fmt4(d.usdBrl), false);
  renderAsset(dashboard::CHART_IBOV, gridCardRect(0, 1), fmt0(d.ibov), false);
  renderAsset(dashboard::CHART_SP500, gridCardRect(1, 1), fmt1(d.sp500), false);
  renderAsset(dashboard::CHART_VIX, gridCardRect(0, 2), fmt2(d.vix), false);
  renderAsset(dashboard::CHART_GOLD, gridCardRect(1, 2), "$ " + fmt1(d.gold), false);

  updateFinanceHeaderWifi(tft_, lastHeaderWifiState_, kColorCardHero, kColorText);
  financeCacheValid_ = true;
}

void UiController::handleHomeTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToMenu();
    return;
  }

  if (pointInRectPad(x, y, heroCardRect(), 6)) {
    currentChartAsset_ = dashboard::CHART_BTC_USD;
    switchToChart();
    return;
  }
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 2; ++col) {
      Rect r = gridCardRect(col, row);
      if (pointInRectPad(x, y, r, 6)) {
        currentChartAsset_ = cardToAssetRectOrder(col, row);
        switchToChart();
        return;
      }
    }
  }
}

// -------- chart --------
static String chartCurrentValueText(dashboard::ChartAsset a, const dashboard::MarketData &d) {
  switch (a) {
    case dashboard::CHART_BTC_USD:
      return "$ " + fmt2(d.btcUsd);
    case dashboard::CHART_BTC_BRL:
      return "R$ " + fmt2(d.btcBrl);
    case dashboard::CHART_USD_BRL:
      return fmt4(d.usdBrl);
    case dashboard::CHART_IBOV:
      return fmt0(d.ibov);
    case dashboard::CHART_SP500:
      return fmt1(d.sp500);
    case dashboard::CHART_VIX:
      return fmt2(d.vix);
    case dashboard::CHART_GOLD:
      return "$ " + fmt1(d.gold);
    default:
      return "--";
  }
}

void UiController::renderChartScreen() {
  tft_.fillScreen(kColorBg);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);

  tft_.fillRect(0, 0, tft_.width(), 24, kColorCardHero);
  tft_.setCursor(8, 8);
  tft_.print(assetChartTitle(currentChartAsset_));
  tft_.setCursor(tft_.width() - 86, 8);
  tft_.print("tap: voltar");

  dashboard::MarketData d = store_.market();
  tft_.setTextSize(2);
  tft_.setCursor(8, 30);
  tft_.print(chartCurrentValueText(currentChartAsset_, d));

  int x0 = 10, y0 = 70;
  int w = tft_.width() - 20;
  int h = tft_.height() - 95;
  tft_.drawRect(x0, y0, w, h, kColorBorder);

  float local[24];
  int count = 0;
  store_.copySeries(currentChartAsset_, local, 24, count);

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
      int px = x0 + 2 + (int)(t * (w - 4));
      float norm = (local[i] - minV) / (maxV - minV);
      int py = y0 + h - 2 - (int)(norm * (h - 4));
      if (lx >= 0) tft_.drawLine(lx, ly, px, py, kColorText);
      lx = px;
      ly = py;
    }

    tft_.setTextSize(1);
    tft_.setTextColor(kColorTextDim, kColorBg);
    tft_.setCursor(x0, y0 + h + 2);
    tft_.print("min ");
    tft_.print(String(minV, 2));
    tft_.setCursor(x0 + w - 90, y0 + h + 2);
    tft_.print("max ");
    tft_.print(String(maxV, 2));
  } else {
    tft_.setTextSize(1);
    tft_.setCursor(x0 + 8, y0 + 8);
    tft_.print("Aguardando historico...");
  }
}

// -------- weather --------
static void drawWeatherIcon(TFT_eSPI &tft, int x, int y, int code, uint16_t fg, uint16_t bg) {
  if (code == 0 || code == 1) {
    tft.fillCircle(x, y, 10, fg);
    tft.fillCircle(x - 3, y - 3, 7, bg);
    return;
  }
  if (code >= 51 || code >= 80) {
    tft.drawRoundRect(x - 12, y - 8, 24, 12, 4, fg);
    tft.drawFastVLine(x - 8, y + 8, 6, fg);
    tft.drawFastVLine(x, y + 8, 6, fg);
    tft.drawFastVLine(x + 8, y + 8, 6, fg);
    return;
  }
  tft.drawRoundRect(x - 14, y - 8, 28, 14, 5, fg);
}

void UiController::drawWeatherLayout() {
  if (weatherLayoutDrawn_) return;
  tft_.fillScreen(kColorBg);
  tft_.fillRect(0, 0, tft_.width(), 24, kColorBg);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(6, 8);
  tft_.print("MENU");
  tft_.setCursor(52, 8);
  dashboard::AppConfig cfg = config_.get();
  String city = cfg.weatherCity.length() ? cfg.weatherCity : "Clima";
  if (city.length() > 18) city = city.substring(0, 18);
  tft_.print(city);

  Rect hero = {8, 28, tft_.width() - 16, 48};
  tft_.drawRoundRect(hero.x, hero.y, hero.w, hero.h, 8, kColorBorder);
  tft_.drawFastVLine(tft_.width() - 64, 34, 36, kColorBorder);

  Rect g1 = {8, 80, (tft_.width() - 22) / 2, 36};
  Rect g2 = {g1.x + g1.w + 6, 80, g1.w, 36};
  Rect g3 = {8, 122, g1.w, 36};
  Rect g4 = {g2.x, 122, g1.w, 36};
  Rect g5 = {8, 164, g1.w, 36};
  Rect g6 = {g2.x, 164, g1.w, 36};
  tft_.drawRoundRect(g1.x, g1.y, g1.w, g1.h, 7, kColorBorder);
  tft_.drawRoundRect(g2.x, g2.y, g2.w, g2.h, 7, kColorBorder);
  tft_.drawRoundRect(g3.x, g3.y, g3.w, g3.h, 7, kColorBorder);
  tft_.drawRoundRect(g4.x, g4.y, g4.w, g4.h, 7, kColorBorder);
  tft_.drawRoundRect(g5.x, g5.y, g5.w, g5.h, 7, kColorBorder);
  tft_.drawRoundRect(g6.x, g6.y, g6.w, g6.h, 7, kColorBorder);

  tft_.fillRect(0, 230, tft_.width(), 10, kColorBg);
  weatherLayoutDrawn_ = true;
}

void UiController::renderWeatherDynamic() {
  if (currentScreen_ != dashboard::SCREEN_WEATHER) return;
  drawWeatherLayout();

  dashboard::WeatherData w = store_.weather();
  struct tm ti;
  bool hasTime = getLocalTime(&ti, 20);
  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t textSize, uint16_t fg) {
    if (cache == next) return;
    tft_.fillRect(x, y, wpx, hpx, kColorBg);
    tft_.setTextColor(fg, kColorBg);
    tft_.setTextSize(textSize);
    tft_.setCursor(x, y);
    tft_.print(next);
    cache = next;
  };

  if (hasTime && ti.tm_sec != lastClockSecond_) {
    lastClockSecond_ = ti.tm_sec;
    char clockLine[48];
    snprintf(clockLine, sizeof(clockLine), "%s %02d/%02d  %02d:%02d:%02d",
             dashboard::domain::timeutils::weekdayPt(ti.tm_wday), ti.tm_mday, ti.tm_mon + 1, ti.tm_hour, ti.tm_min,
             ti.tm_sec);
    drawIfChanged(lastWeatherClock_, String(clockLine), 184, 8, tft_.width() - 186, 12, 1, kColorTextDim);
  }

  drawIfChanged(lastWeatherHeroTemp_, isnan(w.tempC) ? "--.- C" : String(w.tempC, 1) + " C", 14, 34,
                tft_.width() - 86, 16, 2, kColorText);
  drawIfChanged(lastWeatherHeroCond_, w.condition[0] ? String(w.condition) : String("--"), 14, 54,
                tft_.width() - 86, 10, 1, kColorTextDim);
  drawIfChanged(lastWeatherHeroFeels_,
                String("Sens ") + (isnan(w.feelsC) ? "--.-" : String(w.feelsC, 1)) + " C", 14, 64,
                tft_.width() - 86, 10, 1, kColorTextDim);

  int iconCode = 3;
  if (strcmp(w.condition, "Ceu limpo") == 0 || strcmp(w.condition, "Pred. limpo") == 0) iconCode = 0;
  if (strstr(w.condition, "chuva") != nullptr || strstr(w.condition, "Pancadas") != nullptr) iconCode = 80;
  if (iconCode != lastWeatherIconCode_) {
    tft_.fillRect(tft_.width() - 62, 34, 30, 36, kColorBg);
    drawWeatherIcon(tft_, tft_.width() - 47, 50, iconCode, kColorText, kColorBg);
    lastWeatherIconCode_ = iconCode;
  }

  auto drawMetric = [&](int idx, int x, int y, const char *label, const String &val) {
    String next = String(label) + "|" + val;
    if (lastWeatherMetric_[idx] == next) return;
    tft_.fillRect(x + 4, y + 4, (tft_.width() - 22) / 2 - 8, 28, kColorBg);
    tft_.setTextColor(kColorTextDim, kColorBg);
    tft_.setCursor(x + 6, y + 6);
    tft_.print(label);
    tft_.setTextColor(kColorText, kColorBg);
    tft_.setCursor(x + 6, y + 18);
    tft_.print(val);
    lastWeatherMetric_[idx] = next;
  };

  int cw = (tft_.width() - 22) / 2;
  drawMetric(0, 8, 80, "Umidade", isnan(w.humidity) ? "-- %" : String((int)round(w.humidity)) + " %");
  drawMetric(1, 8 + cw + 6, 80, "Vento",
             isnan(w.windKmh) ? "--" : String(w.windKmh, 1) + " km/h " + windDirectionPt(w.windDirDeg));
  drawMetric(2, 8, 122, "Chuva", isnan(w.rainProbPct) ? "-- %" : String((int)round(w.rainProbPct)) + " %");
  drawMetric(3, 8 + cw + 6, 122, "Pressao",
             isnan(w.pressureHpa) ? "-- hPa" : String((int)round(w.pressureHpa)) + " hPa");
  drawMetric(4, 8, 164, "UV", isnan(w.uv) ? "--" : String(w.uv, 1));
  drawMetric(5, 8 + cw + 6, 164, "Precip", isnan(w.precipMm) ? "-- mm" : String(w.precipMm, 1) + " mm");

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
  drawIfChanged(lastWeatherLine1_, line1, 14, 208, tft_.width() - 28, 9, 1, kColorTextDim);

  String moonPhase = (w.moonPhase[0] ? String(w.moonPhase) : String(""));
  int moonIllum = w.moonIllumPct;
  if ((moonPhase.length() == 0 || moonPhase == "--" || moonIllum < 0) &&
      dashboard::domain::timeutils::isClockValid()) {
    char phaseTmp[16] = {0};
    int illumTmp = -1;
    dashboard::domain::moon::calcMoonPhaseNow(time(nullptr), phaseTmp, illumTmp);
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
  drawIfChanged(lastWeatherLine2_, line2, 14, 218, tft_.width() - 28, 9, 1, kColorTextDim);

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
  if (footer != lastWeatherFooter_) {
    tft_.fillRect(0, 230, tft_.width(), 10, kColorBg);
    tft_.setTextColor(kColorTextDim, kColorBg);
    tft_.setCursor(4, 232);
    tft_.print(footer);
    lastWeatherFooter_ = footer;
  }
}

void UiController::handleWeatherTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToMenu();
    return;
  }
}

// -------- touch test --------
void UiController::drawTouchTestScreen() {
  if (touchTestDrawn_) return;
  int w = tft_.width();
  int h = tft_.height();
  tft_.fillScreen(kColorBg);

  tft_.fillRect(0, 0, w, 24, kColorCardHero);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorTextDim, kColorCardHero);
  tft_.setCursor(6, 8);
  tft_.print("VOLTAR");
  tft_.setTextColor(kColorText, kColorCardHero);
  tft_.setCursor(56, 8);
  tft_.print("Teste Touch");

  tft_.setTextColor(kColorTextDim, kColorBg);
  tft_.setCursor(8, 30);
  tft_.print("Raw/Map e ponto no canvas");

  Rect canvas = {8, 86, w - 16, h - 94};
  tft_.drawRect(canvas.x, canvas.y, canvas.w, canvas.h, kColorBorder);

  touchTestDrawn_ = true;
}

void UiController::renderTouchTestDynamic() {
  static int lastDotX = -1;
  static int lastDotY = -1;

  int w = tft_.width();
  int h = tft_.height();
  Rect canvas = {8, 86, w - 16, h - 94};

  uint16_t rx = 0, ry = 0;
  bool down = touch_.readRaw(rx, ry);
  uint16_t mx = 0, my = 0;
  bool mapped = false;
  if (down) mapped = touch_.mapRawToScreen(rx, ry, mx, my, w, h);

  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);
  tft_.fillRect(8, 44, w - 16, 36, kColorBg);
  tft_.setCursor(8, 44);
  tft_.print("Raw: ");
  if (down) {
    tft_.print(rx);
    tft_.print(",");
    tft_.print(ry);
    tft_.print("  Z:");
    tft_.print(touch_.lastZ());
  } else {
    tft_.print("--,--  Z:--");
  }

  tft_.setCursor(8, 58);
  tft_.print("Map: ");
  if (down && mapped) {
    tft_.print(mx);
    tft_.print(",");
    tft_.print(my);
  } else {
    tft_.print("--,--");
  }

  tft_.setCursor(8, 72);
  tft_.print("Cal: ");
  tft_.print(touch_.hasValidMap() ? "OK" : "NAO CAL.");

  if (lastDotX >= 0 && lastDotY >= 0) {
    tft_.fillCircle(lastDotX, lastDotY, 4, kColorCard);
    lastDotX = -1;
    lastDotY = -1;
  }
  if (down && mapped) {
    int dotX = canvas.x + (int)((uint32_t)mx * (uint32_t)(canvas.w - 1) / (uint32_t)(w - 1));
    int dotY = canvas.y + (int)((uint32_t)my * (uint32_t)(canvas.h - 1) / (uint32_t)(h - 1));
    tft_.fillCircle(dotX, dotY, 4, kColorText);
    lastDotX = dotX;
    lastDotY = dotY;
  }
}

void UiController::handleTouchTestTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToSettings();
    return;
  }
}

// -------- Wi‑Fi UI --------
static bool wifiEncIsOpen(uint8_t enc) {
#ifdef WIFI_AUTH_OPEN
  return enc == WIFI_AUTH_OPEN;
#else
  return enc == 0;
#endif
}

static int wifiBarsFromRssi(int32_t rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -65) return 3;
  if (rssi >= -75) return 2;
  if (rssi >= -85) return 1;
  return 0;
}

static void drawWifiBars(TFT_eSPI &tft, int xRight, int yBase, int bars, uint16_t fg, uint16_t bg) {
  const int w = 3;
  const int gap = 2;
  const int maxH = 10;
  int x = xRight - (4 * w + 3 * gap);
  for (int i = 0; i < 4; ++i) {
    int h = (i + 1) * (maxH / 4);
    int y = yBase - h;
    uint16_t c = (i < bars) ? fg : bg;
    tft.fillRect(x, y, w, h, c);
    x += w + gap;
  }
}

void UiController::startWifiScan(bool force) {
  uint32_t now = millis();
  if (!force && (now - wifiScanStartMs_ < 4000)) return;
  wifiScanStartMs_ = now;
  wifiScanCount_ = -1;
  wifiScanPage_ = 0;
  wifiUiMsg_ = "Escaneando redes...";
  wifiUiMsgMs_ = now;

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true);
  wifiDrawn_ = false;
}

void UiController::drawWifiScreen() {
  if (wifiDrawn_) return;
  int w = tft_.width();
  tft_.fillScreen(kColorBg);

  tft_.fillRect(0, 0, w, 24, kColorCardHero);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorTextDim, kColorCardHero);
  tft_.setCursor(6, 8);
  tft_.print("VOLTAR");
  tft_.setTextColor(kColorText, kColorCardHero);
  tft_.setCursor(56, 8);
  tft_.print("WiFi");

  Rect btnScan = {w - 70, 0, 70, 24};
  tft_.setTextColor(kColorTextDim, kColorCardHero);
  int sW = tft_.textWidth("SCAN");
  tft_.setCursor(btnScan.x + (btnScan.w - sW) / 2, 8);
  tft_.print("SCAN");

  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(8, 30);
  tft_.print("Status: ");
  tft_.print((WiFi.status() == WL_CONNECTED) ? "OK" : "OFF");
  if (WiFi.status() == WL_CONNECTED) {
    tft_.print(" ");
    tft_.print(WiFi.localIP().toString());
  }

  dashboard::AppConfig cfg = config_.get();
  String saved = cfg.wifiSsid.length() ? cfg.wifiSsid : WiFi.SSID();
  if (!saved.length()) saved = "(nao definido)";
  if (saved.length() > 26) saved = saved.substring(0, 26);
  tft_.setCursor(8, 44);
  tft_.print("Salvo: ");
  tft_.print(saved);

  tft_.setTextColor(kColorTextDim, kColorBg);
  tft_.setCursor(8, 58);
  String hint;
  if (wifiUiMsg_.length() && (millis() - wifiUiMsgMs_ < 7000)) {
    hint = wifiUiMsg_;
  } else {
    int16_t sc = WiFi.scanComplete();
    if (sc == -1) hint = "Escaneando...";
    if (sc >= 0) hint = String("Encontradas: ") + String(sc) + " (toque p/ conectar)";
    if (sc == -2) hint = "Toque SCAN para buscar redes";
  }
  tft_.print(hint);

  const int rows = 6;
  const int rowStep = 24;
  const int rowH = 22;
  const int listY = 66;

  int total = (wifiScanCount_ >= 0) ? (int)wifiScanCount_ : 0;
  if (total > 0) {
    int maxPage = (total + rows - 1) / rows;
    if (maxPage < 1) maxPage = 1;
    if (wifiScanPage_ >= maxPage) wifiScanPage_ = 0;
  } else {
    wifiScanPage_ = 0;
  }
  int start = wifiScanPage_ * rows;

  for (int i = 0; i < rows; ++i) {
    int idx = start + i;
    Rect r = {8, listY + i * rowStep, w - 16, rowH};
    tft_.fillRoundRect(r.x, r.y, r.w, r.h, 6, kColorCard);
    tft_.drawRoundRect(r.x, r.y, r.w, r.h, 6, kColorBorder);

    if (idx >= total) continue;

    String ssid = WiFi.SSID(idx);
    if (!ssid.length()) ssid = "<oculta>";
    if (ssid.length() > 20) ssid = ssid.substring(0, 20);
    int32_t rssi = WiFi.RSSI(idx);
    uint8_t enc = WiFi.encryptionType(idx);
    bool open = wifiEncIsOpen(enc);

    tft_.setTextSize(1);
    tft_.setTextColor(kColorText, kColorCard);
    tft_.setCursor(r.x + 8, r.y + 7);
    tft_.print(ssid);

    tft_.setTextColor(kColorTextDim, kColorCard);
    String meta = String(rssi) + "dBm";
    int metaW = tft_.textWidth(meta);
    tft_.setCursor(r.x + r.w - 62 - metaW, r.y + 7);
    tft_.print(meta);

    if (!open) {
      tft_.setCursor(r.x + r.w - 58, r.y + 7);
      tft_.print("*");
    }
    int bars = wifiBarsFromRssi(rssi);
    drawWifiBars(tft_, r.x + r.w - 8, r.y + r.h - 4, bars, kColorText, kColorBorder);
  }

  int halfW = (w - 16 - 6) / 2;
  Rect btnPrev = {8, 214, halfW, 22};
  Rect btnNext = {8 + halfW + 6, 214, halfW, 22};
  tft_.fillRoundRect(btnPrev.x, btnPrev.y, btnPrev.w, btnPrev.h, 8, kColorCard);
  tft_.drawRoundRect(btnPrev.x, btnPrev.y, btnPrev.w, btnPrev.h, 8, kColorBorder);
  tft_.fillRoundRect(btnNext.x, btnNext.y, btnNext.w, btnNext.h, 8, kColorCard);
  tft_.drawRoundRect(btnNext.x, btnNext.y, btnNext.w, btnNext.h, 8, kColorBorder);

  tft_.setTextColor(kColorText, kColorCard);
  tft_.setCursor(btnPrev.x + 10, btnPrev.y + 6);
  tft_.print("<");
  tft_.setCursor(btnNext.x + btnNext.w - 16, btnNext.y + 6);
  tft_.print(">");

  wifiDrawn_ = true;
}

void UiController::wifiLoop() {
  if (currentScreen_ == dashboard::SCREEN_WIFIPASS && wifiConnecting_) {
    wifiConnectSelectedPoll();
  }

  if (currentScreen_ != dashboard::SCREEN_WIFI) return;
  int16_t sc = WiFi.scanComplete();
  if (sc >= 0) {
    if (wifiScanCount_ != sc) {
      wifiScanCount_ = sc;
      wifiDrawn_ = false;
    }
  } else if (sc == -2) {
    if (wifiScanCount_ != -1) {
      wifiScanCount_ = -1;
      wifiDrawn_ = false;
    }
  }
  if (!wifiDrawn_) drawWifiScreen();
}

void UiController::handleWifiTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    WiFi.scanDelete();
    switchToSettings();
    return;
  }

  int w = tft_.width();
  Rect btnScan = {w - 70, 0, 70, 24};
  if (pointInRectPad(x, y, btnScan, 4)) {
    startWifiScan(true);
    return;
  }

  int halfW = (w - 16 - 6) / 2;
  Rect btnPrev = {8, 214, halfW, 22};
  Rect btnNext = {8 + halfW + 6, 214, halfW, 22};
  if (pointInRectPad(x, y, btnPrev, 6)) {
    if (wifiScanPage_ > 0) wifiScanPage_--;
    wifiDrawn_ = false;
    drawWifiScreen();
    return;
  }
  if (pointInRectPad(x, y, btnNext, 6)) {
    wifiScanPage_++;
    wifiDrawn_ = false;
    drawWifiScreen();
    return;
  }

  const int rows = 6;
  const int rowStep = 24;
  const int rowH = 22;
  const int listY = 66;

  int total = (wifiScanCount_ >= 0) ? (int)wifiScanCount_ : 0;
  int start = wifiScanPage_ * rows;
  for (int i = 0; i < rows; ++i) {
    int idx = start + i;
    Rect r = {8, listY + i * rowStep, w - 16, rowH};
    if (idx < total && pointInRectPad(x, y, r, 6)) {
      switchToWifiPass(idx);
      return;
    }
  }
}

static void drawKey(TFT_eSPI &tft, const Rect &r, const char *label, bool active, uint16_t text,
                    uint16_t bg, uint16_t border) {
  uint16_t fill = active ? text : bg;
  uint16_t fg = active ? bg : text;
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, fill);
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 6, border);
  tft.setTextColor(fg, fill);
  int w = tft.textWidth(label);
  tft.setCursor(r.x + (r.w - w) / 2, r.y + 6);
  tft.print(label);
}

void UiController::drawWifiPassScreen() {
  if (wifiPassDrawn_) return;
  int w = tft_.width();
  tft_.fillScreen(kColorBg);

  tft_.fillRect(0, 0, w, 24, kColorCardHero);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorTextDim, kColorCardHero);
  tft_.setCursor(6, 8);
  tft_.print("VOLTAR");
  tft_.setTextColor(kColorText, kColorCardHero);
  tft_.setCursor(56, 8);
  tft_.print("Senha WiFi");

  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(8, 30);
  String ssid = wifiSelectedSsid_.length() ? wifiSelectedSsid_ : "(nao selecionado)";
  if (ssid.length() > 26) ssid = ssid.substring(0, 26);
  tft_.print("Rede: ");
  tft_.print(ssid);

  String msg;
  if (wifiUiMsg_.length() && (millis() - wifiUiMsgMs_ < 9000)) msg = wifiUiMsg_;
  tft_.setTextColor(kColorTextDim, kColorBg);
  tft_.setCursor(8, 44);
  tft_.print(msg);

  // Password line (masked)
  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(8, 58);
  tft_.print("Senha: ");
  String masked;
  for (size_t i = 0; i < wifiPassInput_.length(); ++i) masked += "*";
  tft_.print(masked);

  // Keyboard grid
  const int cols = 10;
  const int gapX = 2;
  const int gapY = 4;
  const int keyH = 24;
  const int gridW = (w - 16);
  int keyW = (gridW - gapX * (cols - 1)) / cols;
  if (keyW < 22) keyW = 22;
  int usedW = keyW * cols + gapX * (cols - 1);
  int x0 = (w - usedW) / 2;
  int y0 = 70;

  tft_.setTextSize(1);
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; col < cols; ++col) {
      Rect r = {x0 + col * (keyW + gapX), y0 + row * (keyH + gapY), keyW, keyH};
      tft_.fillRoundRect(r.x, r.y, r.w, r.h, 6, kColorCard);
      tft_.drawRoundRect(r.x, r.y, r.w, r.h, 6, kColorBorder);
      char ch = '\0';
      if (!wifiKbSymbols_) {
        static const char *ROW0 = "qwertyuiop";
        static const char *ROW1 = "asdfghjkl<";
        static const char *ROW2 = "zxcvbnm_.-";
        static const char *ROW3 = "1234567890";
        const char *rows[] = {ROW0, ROW1, ROW2, ROW3};
        ch = rows[row][col];
        if (ch >= 'a' && ch <= 'z' && wifiKbShift_) ch = (char)toupper((int)ch);
      } else {
        static const char *ROW0 = "1234567890";
        static const char *ROW1 = "!@#$%&*()?";
        static const char *ROW2 = "+-_=/:;.,<";
        static const char *ROW3 = "[]{}<>\\\"'~";
        const char *rows[] = {ROW0, ROW1, ROW2, ROW3};
        ch = rows[row][col];
      }
      tft_.setTextColor(kColorText, kColorCard);
      char buf[2] = {ch, 0};
      int tw = tft_.textWidth(buf);
      tft_.setCursor(r.x + (r.w - tw) / 2, r.y + 6);
      tft_.print(buf);
    }
  }

  // Action row
  int actY = y0 + 4 * (keyH + gapY);
  int actGap = 6;
  int actW = (w - 16 - 3 * actGap) / 4;
  Rect btnToggle = {8, actY, actW, 22};
  Rect btnShift = {8 + actW + actGap, actY, actW, 22};
  Rect btnSpace = {8 + 2 * (actW + actGap), actY, actW, 22};
  Rect btnClear = {8 + 3 * (actW + actGap), actY, actW, 22};
  drawKey(tft_, btnToggle, wifiKbSymbols_ ? "ABC" : "#+=", false, kColorText, kColorCard, kColorBorder);
  drawKey(tft_, btnShift, "SHIFT", (!wifiKbSymbols_ && wifiKbShift_), kColorText, kColorCard, kColorBorder);
  drawKey(tft_, btnSpace, "ESPACO", false, kColorText, kColorCard, kColorBorder);
  drawKey(tft_, btnClear, "LIMPAR", false, kColorText, kColorCard, kColorBorder);

  // Connect button
  Rect btnConn = {8, 214, w - 16, 22};
  tft_.fillRoundRect(btnConn.x, btnConn.y, btnConn.w, btnConn.h, 10, kColorCard);
  tft_.drawRoundRect(btnConn.x, btnConn.y, btnConn.w, btnConn.h, 10, kColorBorder);
  tft_.setTextColor(kColorText, kColorCard);
  tft_.setTextSize(2);
  const char *connLabel = wifiConnecting_ ? "CONECTANDO..." : "CONECTAR";
  int cW = tft_.textWidth(connLabel);
  tft_.setCursor(btnConn.x + (btnConn.w - cW) / 2, btnConn.y + 3);
  tft_.print(connLabel);
  tft_.setTextSize(1);

  wifiPassDrawn_ = true;
}

static const char *wlStatusName(wl_status_t s) {
  switch (s) {
    case WL_IDLE_STATUS:
      return "IDLE";
    case WL_NO_SSID_AVAIL:
      return "SEM SSID";
    case WL_SCAN_COMPLETED:
      return "SCAN OK";
    case WL_CONNECTED:
      return "CONECTADO";
    case WL_CONNECT_FAILED:
      return "FALHOU";
    case WL_CONNECTION_LOST:
      return "PERDEU";
    case WL_DISCONNECTED:
      return "DESC";
    default:
      return "N/D";
  }
}

void UiController::wifiConnectSelectedStart() {
  if (!wifiSelectedSsid_.length()) {
    wifiUiMsg_ = "Selecione uma rede";
    wifiUiMsgMs_ = millis();
    return;
  }

  if (!wifiEncIsOpen(wifiSelectedEnc_)) {
    int n = (int)wifiPassInput_.length();
    if (n < 8) {
      wifiUiMsg_ = "Senha invalida (min 8)";
      wifiUiMsgMs_ = millis();
      return;
    }
  } else {
    wifiPassInput_ = "";
  }

  dashboard::AppConfig cfg = config_.get();
  cfg.wifiSsid = wifiSelectedSsid_;
  cfg.wifiPass = wifiPassInput_;
  config_.set(cfg);
  config_.save();
  sendCommand(dashboard::CommandType::WifiConfigChanged);

  wifiUiMsg_ = "Conectando...";
  wifiUiMsgMs_ = millis();
  wifiConnecting_ = true;
  wifiConnectStartMs_ = millis();
  wifiConnectLastUiMs_ = 0;

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.disconnect(false, false);

  if (wifiPassInput_.length())
    WiFi.begin(wifiSelectedSsid_.c_str(), wifiPassInput_.c_str());
  else
    WiFi.begin(wifiSelectedSsid_.c_str());

  wifiPassDrawn_ = false;
  drawWifiPassScreen();
}

void UiController::wifiConnectSelectedPoll() {
  uint32_t now = millis();
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) {
    wifiConnecting_ = false;
    wifiUiMsg_ = String("Conectado: ") + WiFi.localIP().toString();
    wifiUiMsgMs_ = now;
    store_.clearFailure();
    wifiPassDrawn_ = false;
    drawWifiPassScreen();
    // Auto-volta
    vTaskDelay(pdMS_TO_TICKS(300));
    switchToSettings();
    return;
  }

  if (now - wifiConnectStartMs_ > 20000) {
    wifiConnecting_ = false;
    wifiUiMsg_ = String("Falha: ") + wlStatusName(st);
    wifiUiMsgMs_ = now;
    store_.recordFailure(dashboard::FAIL_WIFI, wifiUiMsg_);
    wifiPassDrawn_ = false;
    drawWifiPassScreen();
    return;
  }

  if (now - wifiConnectLastUiMs_ > 900) {
    wifiUiMsg_ = String("Conectando (") + wlStatusName(st) + ")...";
    wifiUiMsgMs_ = now;
    wifiPassDrawn_ = false;
    drawWifiPassScreen();
    wifiConnectLastUiMs_ = now;
  }
}

void UiController::handleWifiPassTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToWifi();
    return;
  }

  int w = tft_.width();
  Rect btnConn = {8, 214, w - 16, 22};
  if (pointInRectPad(x, y, btnConn, 6)) {
    if (!wifiConnecting_) wifiConnectSelectedStart();
    return;
  }

  int actY = 70 + 4 * (24 + 4);
  int actGap = 6;
  int actW = (w - 16 - 3 * actGap) / 4;
  Rect btnToggle = {8, actY, actW, 22};
  Rect btnShift = {8 + actW + actGap, actY, actW, 22};
  Rect btnSpace = {8 + 2 * (actW + actGap), actY, actW, 22};
  Rect btnClear = {8 + 3 * (actW + actGap), actY, actW, 22};

  if (pointInRectPad(x, y, btnToggle, 6)) {
    wifiKbSymbols_ = !wifiKbSymbols_;
    if (wifiKbSymbols_) wifiKbShift_ = false;
    wifiPassDrawn_ = false;
    drawWifiPassScreen();
    return;
  }
  if (pointInRectPad(x, y, btnShift, 6)) {
    if (!wifiKbSymbols_) wifiKbShift_ = !wifiKbShift_;
    wifiPassDrawn_ = false;
    drawWifiPassScreen();
    return;
  }
  if (pointInRectPad(x, y, btnSpace, 6)) {
    if (wifiPassInput_.length() < 63) wifiPassInput_ += " ";
    wifiPassDrawn_ = false;
    drawWifiPassScreen();
    return;
  }
  if (pointInRectPad(x, y, btnClear, 6)) {
    wifiPassInput_ = "";
    wifiPassDrawn_ = false;
    drawWifiPassScreen();
    return;
  }

  const int cols = 10;
  const int gapX = 2;
  const int gapY = 4;
  const int keyH = 24;
  const int gridW = (w - 16);
  int keyW = (gridW - gapX * (cols - 1)) / cols;
  if (keyW < 22) keyW = 22;
  int usedW = keyW * cols + gapX * (cols - 1);
  int x0 = (w - usedW) / 2;
  int y0 = 70;

  if (y < y0 || y >= (y0 + 4 * (keyH + gapY))) return;
  int row = (y - y0) / (keyH + gapY);
  int col = (x - x0) / (keyW + gapX);
  if (col < 0 || col >= cols) return;
  Rect r = {x0 + col * (keyW + gapX), y0 + row * (keyH + gapY), keyW, keyH};
  if (!pointInRectPad(x, y, r, 0)) return;

  char ch = '\0';
  if (!wifiKbSymbols_) {
    static const char *ROW0 = "qwertyuiop";
    static const char *ROW1 = "asdfghjkl<";
    static const char *ROW2 = "zxcvbnm_.-";
    static const char *ROW3 = "1234567890";
    const char *rows[] = {ROW0, ROW1, ROW2, ROW3};
    ch = rows[row][col];
    if (ch >= 'a' && ch <= 'z' && wifiKbShift_) ch = (char)toupper((int)ch);
  } else {
    static const char *ROW0 = "1234567890";
    static const char *ROW1 = "!@#$%&*()?";
    static const char *ROW2 = "+-_=/:;.,<";
    static const char *ROW3 = "[]{}<>\\\"'~";
    const char *rows[] = {ROW0, ROW1, ROW2, ROW3};
    ch = rows[row][col];
  }

  if (ch == '<') {
    if (wifiPassInput_.length()) wifiPassInput_.remove(wifiPassInput_.length() - 1);
  } else {
    if (wifiPassInput_.length() < 63) wifiPassInput_ += String(ch);
  }
  wifiPassDrawn_ = false;
  drawWifiPassScreen();
}

// -------- singreh --------
void UiController::drawSingrehLayout() {
  if (singrehLayoutDrawn_) return;
  tft_.fillScreen(kColorBg);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(6, 8);
  tft_.print("MENU");
  tft_.setCursor(52, 8);
  tft_.print("SINGREH - GO");
  tft_.setCursor(tft_.width() - 34, 8);
  tft_.print("PROX");

  tft_.drawRoundRect(8, 28, tft_.width() - 16, 56, 8, kColorBorder);
  tft_.drawRoundRect(8, 88, tft_.width() - 16, 56, 8, kColorBorder);

  int cw = (tft_.width() - 22) / 2;
  tft_.drawRoundRect(8, 148, cw, 36, 7, kColorBorder);
  tft_.drawRoundRect(8 + cw + 6, 148, cw, 36, 7, kColorBorder);
  tft_.drawRoundRect(8, 188, cw, 36, 7, kColorBorder);
  tft_.drawRoundRect(8 + cw + 6, 188, cw, 36, 7, kColorBorder);

  tft_.fillRect(0, 230, tft_.width(), 10, kColorBg);
  singrehLayoutDrawn_ = true;
}

static void drawSingrehSparkline(TFT_eSPI &tft, const dashboard::SingrehData &s, uint16_t border,
                                 uint16_t text, uint16_t dim, uint16_t bg) {
  int x = 12, y = 102, w = tft.width() - 24, h = 34;
  tft.fillRect(x, y, w, h, bg);
  tft.drawRect(x, y, w, h, border);
  if (s.levelHistCount < 2) {
    tft.setTextColor(dim, bg);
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
    if (lx >= 0) tft.drawLine(lx, ly, px, py, text);
    lx = px;
    ly = py;
  }
}

void UiController::renderSingrehDynamic() {
  if (currentScreen_ != dashboard::SCREEN_SINGREH) return;
  drawSingrehLayout();
  dashboard::SingrehData s = store_.singreh();

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft_.fillRect(x, y, wpx, hpx, kColorBg);
    tft_.setTextColor(fg, kColorBg);
    tft_.setTextSize(size);
    tft_.setCursor(x, y);
    tft_.print(next);
    cache = next;
  };

  struct tm ti;
  if (getLocalTime(&ti, 20) && ti.tm_sec != lastClockSecond_) {
    lastClockSecond_ = ti.tm_sec;
    char clk[32];
    snprintf(clk, sizeof(clk), "%s %02d/%02d %02d:%02d:%02d",
             dashboard::domain::timeutils::weekdayPt(ti.tm_wday), ti.tm_mday, ti.tm_mon + 1, ti.tm_hour, ti.tm_min,
             ti.tm_sec);
    drawIfChanged(lastSingrehHeaderClock_, String(clk), 136, 8, 122, 12, 1, kColorTextDim);
  }

  String trend = (s.trend > 0) ? "Subindo ^" : ((s.trend < 0) ? "Descendo v" : "Estavel ->");
  String hero1 = (s.stationName[0] ? String(s.stationName) : String("Estacao GO"));
  String hero2 = "Nivel " + (isnan(s.levelM) ? String("--.--") : String(s.levelM, 2)) +
                 " m  d=" + (isnan(s.deltaLevelM) ? String("--") : String(s.deltaLevelM, 2));
  String hero3 = trend + "  " + (s.riverName[0] ? String(s.riverName) : String("Rio N/D"));
  drawIfChanged(lastSingrehHero1_, hero1, 12, 34, tft_.width() - 20, 10, 1, kColorText);
  drawIfChanged(lastSingrehHero2_, hero2, 12, 49, tft_.width() - 20, 12, 1, kColorText);
  drawIfChanged(lastSingrehHero3_, hero3, 12, 64, tft_.width() - 20, 10, 1, kColorTextDim);

  int cw = (tft_.width() - 22) / 2;
  auto drawMetric = [&](int idx, int x, int y, const char *label, const String &val) {
    String full = String(label) + "|" + val;
    if (lastSingrehMetric_[idx] == full) return;
    tft_.fillRect(x + 4, y + 4, cw - 8, 28, kColorBg);
    tft_.setTextColor(kColorTextDim, kColorBg);
    tft_.setCursor(x + 6, y + 6);
    tft_.print(label);
    tft_.setTextColor(kColorText, kColorBg);
    tft_.setCursor(x + 6, y + 18);
    tft_.print(val);
    lastSingrehMetric_[idx] = full;
  };

  drawMetric(0, 8, 148, "Vazao", isnan(s.flowM3s) ? "-- m3/s" : String(s.flowM3s, 1) + " m3/s");
  drawMetric(1, 8 + cw + 6, 148, "Chuva24h", String(s.rain24hMm, 1) + " mm");
  drawMetric(2, 8, 188, "Chuva72h", String(s.rain7dMm, 1) + " mm");
  drawMetric(3, 8 + cw + 6, 188, "Ultima", s.lastDataTime[0] ? String(s.lastDataTime) : String("--"));

  static int lastHistCount = -1;
  static float lastHistTail = NAN;
  float tail = (s.levelHistCount > 0) ? s.levelHist[s.levelHistCount - 1] : NAN;
  if (lastHistCount != s.levelHistCount || tail != lastHistTail) {
    drawSingrehSparkline(tft_, s, kColorBorder, kColorText, kColorTextDim, kColorBg);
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
  if (footer != lastSingrehFooter_) {
    tft_.fillRect(0, 230, tft_.width(), 10, kColorBg);
    tft_.setTextColor(kColorTextDim, kColorBg);
    tft_.setCursor(4, 232);
    tft_.print(footer);
    lastSingrehFooter_ = footer;
  }
}

void UiController::handleSingrehTouch(int x, int y) {
  bool hitMenu = pointInRectPad(x, y, singrehMenuHitRect(), 6);
  if (hitMenu) {
    switchToMenu();
    return;
  }

  bool hitNext = pointInRectPad(x, y, singrehNextButtonRect(), 6);
  if (!hitNext) {
    // fallback: qualquer toque fora de MENU avança
    hitNext = true;
  }
  if (!hitNext) return;

  sendCommand(dashboard::CommandType::SingrehNextStation);
  sendCommand(dashboard::CommandType::SingrehForceRefresh);
  lastSingrehFooter_ = "";
  renderSingrehDynamic();
}

// -------- astro --------
void UiController::drawAstroLayout() {
  if (astroLayoutDrawn_) return;
  tft_.fillScreen(kColorBg);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(6, 8);
  tft_.print("MENU");
  tft_.setCursor(52, 8);
  tft_.print("Astronomico");

  tft_.drawRoundRect(8, 28, tft_.width() - 16, 40, 8, kColorBorder);     // lua
  tft_.drawRoundRect(8, 72, tft_.width() - 16, 24, 7, kColorBorder);     // sol
  tft_.drawRoundRect(8, 100, tft_.width() - 16, 44, 7, kColorBorder);    // crepusculos
  tft_.drawRoundRect(8, 148, tft_.width() - 16, 36, 7, kColorBorder);    // planetas
  tft_.drawRoundRect(8, 188, tft_.width() - 16, 40, 7, kColorBorder);    // eventos
  tft_.fillRect(0, 230, tft_.width(), 10, kColorBg);
  astroLayoutDrawn_ = true;
}

void UiController::renderAstroDynamic() {
  if (currentScreen_ != dashboard::SCREEN_ASTRO) return;
  drawAstroLayout();
  dashboard::AstroData a = store_.astro();

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft_.fillRect(x, y, wpx, hpx, kColorBg);
    tft_.setTextColor(fg, kColorBg);
    tft_.setTextSize(size);
    tft_.setCursor(x, y);
    tft_.print(next);
    cache = next;
  };

  struct tm ti;
  if (getLocalTime(&ti, 20) && ti.tm_sec != lastClockSecond_) {
    lastClockSecond_ = ti.tm_sec;
    char clk[32];
    snprintf(clk, sizeof(clk), "%s %02d/%02d %02d:%02d:%02d",
             dashboard::domain::timeutils::weekdayPt(ti.tm_wday), ti.tm_mday, ti.tm_mon + 1, ti.tm_hour, ti.tm_min,
             ti.tm_sec);
    drawIfChanged(lastAstroClock_, String(clk), 190, 8, 126, 10, 1, kColorTextDim);
  }

  String moon1 = String("Lua: ") + (a.moonPhase[0] ? String(a.moonPhase) : String("--"));
  String moon2 = String("Ilum ") + (a.moonIllumPct >= 0 ? String(a.moonIllumPct) : String(-1)) +
                 "%  Idade " + (isnan(a.moonAgeDays) ? String("--") : String(a.moonAgeDays, 1)) + "d";
  if (a.moonIllumPct < 0) moon2 = "Ilum --%  Idade --";
  drawIfChanged(lastAstroMoon1_, moon1, 12, 34, tft_.width() - 24, 10, 1, kColorText);
  drawIfChanged(lastAstroMoon2_, moon2, 12, 48, tft_.width() - 24, 10, 1, kColorTextDim);

  String sol = String("Sol ") + (a.sunrise[0] ? String(a.sunrise) : String("--:--")) + " / " +
               (a.sunset[0] ? String(a.sunset) : String("--:--")) + "  Dia " +
               (a.dayLength[0] ? String(a.dayLength) : String("--:--:--"));
  drawIfChanged(lastAstroSun_, sol, 12, 79, tft_.width() - 24, 10, 1, kColorText);

  String tw1 = String("Civil ") + (a.civilBegin[0] ? String(a.civilBegin) : String("--:--")) + " - " +
               (a.civilEnd[0] ? String(a.civilEnd) : String("--:--"));
  String tw2 = String("Nautico ") + (a.nautBegin[0] ? String(a.nautBegin) : String("--:--")) + " - " +
               (a.nautEnd[0] ? String(a.nautEnd) : String("--:--"));
  String tw3 = String("Astron. ") + (a.astroBegin[0] ? String(a.astroBegin) : String("--:--")) + " - " +
               (a.astroEnd[0] ? String(a.astroEnd) : String("--:--"));
  drawIfChanged(lastAstroTw1_, tw1, 12, 106, tft_.width() - 24, 10, 1, kColorTextDim);
  drawIfChanged(lastAstroTw2_, tw2, 12, 118, tft_.width() - 24, 10, 1, kColorTextDim);
  drawIfChanged(lastAstroTw3_, tw3, 12, 130, tft_.width() - 24, 10, 1, kColorTextDim);

  const char *pName[5] = {"Me", "Ve", "Ma", "Ju", "Sa"};
  for (int i = 0; i < 5; ++i) {
    String line = String(pName[i]) + ":" + (a.planetStatus[i][0] ? String(a.planetStatus[i]) : String("OFF"));
    int x = 12 + (i % 3) * 102;
    int y = (i < 3) ? 154 : 166;
    drawIfChanged(lastAstroPlanet_[i], line, x, y, 98, 10, 1, kColorText);
  }

  for (int i = 0; i < 3; ++i) {
    String ev = "--/-- --";
    if (i < a.eventCount && a.eventDate[i][0] && a.eventTitle[i][0]) {
      ev = String(a.eventDate[i]) + " " + String(a.eventTitle[i]);
    }
    drawIfChanged(lastAstroEvent_[i], ev, 12, 194 + i * 10, tft_.width() - 24, 10, 1, kColorText);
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
  if (footer != lastAstroFooter_) {
    tft_.fillRect(0, 230, tft_.width(), 10, kColorBg);
    tft_.setTextColor(kColorTextDim, kColorBg);
    tft_.setCursor(4, 232);
    tft_.print(footer);
    lastAstroFooter_ = footer;
  }
}

void UiController::handleAstroTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToMenu();
    return;
  }
}

// -------- status --------
static String formatUptime(uint32_t ms) {
  uint32_t s = ms / 1000UL;
  uint32_t d = s / 86400UL;
  s %= 86400UL;
  uint32_t h = s / 3600UL;
  s %= 3600UL;
  uint32_t m = s / 60UL;
  s %= 60UL;
  char out[24];
  snprintf(out, sizeof(out), "%lu %02lu:%02lu:%02lu", (unsigned long)d, (unsigned long)h, (unsigned long)m,
           (unsigned long)s);
  return String(out);
}

static int wifiLevelBars(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -65) return 3;
  if (rssi >= -75) return 2;
  if (rssi >= -85) return 1;
  return 0;
}

void UiController::drawStatusScreenFull() {
  if (statusLayoutDrawn_) return;
  tft_.fillScreen(kColorBg);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(6, 8);
  tft_.print("MENU  STATUS ESP32");
  tft_.drawFastHLine(0, 20, tft_.width(), kColorBorder);
  tft_.setCursor(4, 112);
  tft_.print("APIs:");
  tft_.drawFastHLine(0, 224, tft_.width(), kColorBorder);
  statusLayoutDrawn_ = true;
}

void UiController::renderStatusScreenPartial() {
  if (currentScreen_ != dashboard::SCREEN_STATUS) return;
  drawStatusScreenFull();
  dashboard::SystemMetrics s = store_.system();

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft_.fillRect(x, y, wpx, hpx, kColorBg);
    tft_.setTextColor(fg, kColorBg);
    tft_.setTextSize(size);
    tft_.setCursor(x, y);
    tft_.print(next);
    cache = next;
  };

  int bars = wifiLevelBars(s.rssi);
  String l1 = String("WIFI  : ") + (s.wifiStatus == WL_CONNECTED ? "OK " : "OFF") + " RSSI " + String(s.rssi) +
              "dBm [" + String(bars) + "/4]";
  String l2 = String("SSID  : ") + String(s.ssid);
  String l3 = String("IP    : ") + String(s.ip) + " GW " + String(s.gw);
  String l4 = String("DNS   : ") + String(s.dns);
  String l5 = String("UP    : ") + formatUptime(millis()) + "  BOOT " + String(s.bootCount);
  String l6 = String("RESET : ") + String(s.resetReason);
  String l7 =
      String("HEAP  : ") + String(s.freeHeap / 1024) + "k free  " + String(s.minFreeHeap / 1024) + "k min";
  String l8 =
      String("MEM   : ") + String(s.heapSize / 1024) + "k heap  " + String(s.largestBlock / 1024) + "k block";
  String l9 = String("CPU   : ") + String(s.cpuMhz) + "MHz";
  if (s.tempSupported) l9 += "  TEMP " + String(s.cpuTempC, 1) + "C";
  String l10 = String("FLASH : ") + String(s.flashSize / (1024 * 1024)) + "M  SKETCH " + String(s.sketchSize / 1024) +
               "k";
  if (s.psramSize > 0) {
    l10 += "  PSRAM " + String(s.psramFree / 1024) + "/" + String(s.psramSize / 1024) + "k";
  }

  drawIfChanged(lastStatusHeader_, l1, 4, 24, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusWifi_, l2, 4, 34, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusMem_, l3, 4, 44, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusSys_, l4, 4, 54, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusUptime_, l5, 4, 64, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusStorage_, l6, 4, 74, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusFooter_, l7, 4, 84, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusLine8_, l8, 4, 94, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusLine9_, l9, 4, 104, tft_.width() - 8, 9, 1, kColorText);
  drawIfChanged(lastStatusLine10_, l10, 4, 114, tft_.width() - 8, 9, 1, kColorText);

  dashboard::ApiEndpointId show[5] = {dashboard::API_AWESOME, dashboard::API_YAHOO, dashboard::API_OPEN_METEO,
                                      dashboard::API_SINGREH, dashboard::API_ONS};
  for (int i = 0; i < 5; ++i) {
    dashboard::ApiMetric m = store_.apiMetric(show[i]);
    uint32_t okAge = (m.lastOkMs > 0) ? ((millis() - m.lastOkMs) / 1000UL) : 9999;
    String line = String(endpointShortName(show[i])) + " L" + String(m.lastLatencyMs) + "ms H" +
                  String(m.lastHttpCode) + " OK-" + String(okAge) + "s F" + String(m.failCount);
    drawIfChanged(lastStatusApi_[i], line, 4, 124 + i * 10, tft_.width() - 8, 9, 1, kColorText);
  }

  dashboard::FailureSource fsrc = store_.lastFailureSource();
  String fdet = store_.lastFailureDetail();
  uint32_t fms = store_.lastFailureMs();
  uint32_t okMs = store_.lastAnyApiOkMs();

  String footer;
  bool recovered = (fsrc != dashboard::FAIL_NONE && okMs > 0 && okMs >= fms);
  if (fsrc == dashboard::FAIL_NONE || recovered) {
    footer = "Falha: nenhuma";
    if (recovered) footer += " (recuperado)";
  } else {
    uint32_t age = (fms > 0) ? ((millis() - fms) / 1000UL) : 0;
    footer = String("Falha ") + failureSourceName(fsrc) + " " + fdet + " ha " + String(age) + "s";
  }
  drawIfChanged(lastStatusFail_, footer, 4, 230, tft_.width() - 8, 9, 1, kColorTextDim);
}

void UiController::handleStatusTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToMenu();
    return;
  }
}

// -------- reservatorios --------
static const char *trendArrow(int t) {
  if (t > 0) return "^";
  if (t < 0) return "v";
  return "->";
}

void UiController::drawReservatoriosFull() {
  if (reservLayoutDrawn_) return;
  tft_.fillScreen(kColorBg);
  tft_.setTextSize(1);
  tft_.setTextColor(kColorText, kColorBg);
  tft_.setCursor(4, 8);
  tft_.print("MENU  RESERVATORIOS-GO");
  tft_.drawFastHLine(0, 20, tft_.width(), kColorBorder);
  tft_.drawFastHLine(0, 46, tft_.width(), kColorBorder);
  tft_.drawFastHLine(0, 224, tft_.width(), kColorBorder);
  reservLayoutDrawn_ = true;
}

void UiController::renderReservatoriosPartial() {
  if (currentScreen_ != dashboard::SCREEN_RESERVATORIOS) return;
  drawReservatoriosFull();

  dashboard::ReservatorioItem items[8];
  int n = 0;
  uint32_t okMs = 0;
  String err;
  store_.getReservatorios(items, n, okMs, err);

  auto drawIfChanged = [&](String &cache, const String &next, int x, int y, int wpx, int hpx,
                           uint8_t size, uint16_t fg) {
    if (cache == next) return;
    tft_.fillRect(x, y, wpx, hpx, kColorBg);
    tft_.setTextColor(fg, kColorBg);
    tft_.setTextSize(size);
    tft_.setCursor(x, y);
    tft_.print(next);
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
  String hero = String("Media: ") + (isnan(media) ? String("--") : String(media, 1)) + "%  OK:" + String(ok) +
                " A:" + String(warn) + " C:" + String(crit) + "  upd " + String(ageMin) + "m";
  drawIfChanged(lastReservHero_, hero, 4, 30, tft_.width() - 8, 12, 1, kColorText);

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
    drawIfChanged(lastReservLine_[line], s, 4, 52 + line * 20, tft_.width() - 8, 9, 1, kColorText);

    String s2 = String("  ") + items[i].supplyStatus + " | " + items[i].source;
    drawIfChanged(lastReservLine2_[line], s2, 4, 62 + line * 20, tft_.width() - 8, 9, 1, kColorTextDim);
    line++;
  }
  for (int i = line; i < 8; ++i) {
    String empty;
    drawIfChanged(lastReservLine_[i], empty, 4, 52 + i * 20, tft_.width() - 8, 9, 1, kColorText);
    drawIfChanged(lastReservLine2_[i], empty, 4, 62 + i * 20, tft_.width() - 8, 9, 1, kColorTextDim);
  }

  String hdr = String("WiFi:") + (WiFi.status() == WL_CONNECTED ? "OK" : "OFF");
  drawIfChanged(lastReservHeader_, hdr, 220, 8, 96, 10, 1, kColorTextDim);

  String footer = String("Fonte: ONS/ANA | ");
  if (err.length()) {
    footer += err;
  } else {
    footer += "ultima falha: nenhuma";
  }
  drawIfChanged(lastReservFooter_, footer, 4, 230, tft_.width() - 8, 9, 1, kColorTextDim);
}

void UiController::handleReservTouch(int x, int y) {
  if (pointInRectPad(x, y, menuButtonRect(), 6)) {
    switchToMenu();
    return;
  }
}

}  // namespace dashboard::ui
