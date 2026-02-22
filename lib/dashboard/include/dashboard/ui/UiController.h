#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "dashboard/core/ConfigStore.h"
#include "dashboard/core/Commands.h"
#include "dashboard/core/DataStore.h"
#include "dashboard/core/Types.h"
#include "dashboard/hal/TouchController.h"
#include "dashboard/services/PortalService.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace dashboard::ui {

class UiController {
 public:
  UiController(dashboard::ConfigStore &config, dashboard::DataStore &store,
               dashboard::services::PortalService &portal, QueueHandle_t commandQueue)
      : config_(config), store_(store), portal_(portal), commandQueue_(commandQueue) {}

  void begin();
  void loop();
  void setCommandQueue(QueueHandle_t q) { commandQueue_ = q; }

  bool wifiWizardActive() const { return wifiWizardActive_; }
  bool portalActive() const { return portal_.active(); }

 private:
  dashboard::ConfigStore &config_;
  dashboard::DataStore &store_;
  dashboard::services::PortalService &portal_;
  QueueHandle_t commandQueue_ = nullptr;

  TFT_eSPI tft_;
  dashboard::hal::TouchController touch_;

  // --- UI constants/theme ---
  static constexpr uint16_t kColorBg = TFT_BLACK;
  static constexpr uint16_t kColorCard = TFT_BLACK;
  static constexpr uint16_t kColorCardHero = TFT_BLACK;
  static constexpr uint16_t kColorText = 0x07E0;      // green
  static constexpr uint16_t kColorTextDim = 0x07E0;   // force same green
  static constexpr uint16_t kColorBorder = 0x07E0;    // force same green

  // Touch interaction tuning
  static constexpr uint32_t kTouchMinPressMs = 45;
  static constexpr uint32_t kTouchDebounceMs = 140;

  // Timers
  static constexpr uint32_t kUiRefreshMs = 500;

  // --- State ---
  dashboard::ScreenMode currentScreen_ = dashboard::SCREEN_MENU;
  dashboard::ChartAsset currentChartAsset_ = dashboard::CHART_BTC_USD;

  // touch state
  bool touchWasDown_ = false;
  bool touchTapCandidate_ = false;
  bool touchActionLocked_ = false;
  uint16_t touchStartX_ = 0;
  uint16_t touchStartY_ = 0;
  uint16_t touchLastX_ = 0;
  uint16_t touchLastY_ = 0;
  uint32_t touchStartMs_ = 0;
  uint32_t lastTouchEventMs_ = 0;
  dashboard::ScreenMode touchStartScreen_ = dashboard::SCREEN_MENU;

  // ui draw/cache flags
  bool menuDrawn_ = false;
  bool financeLayoutDrawn_ = false;
  bool weatherLayoutDrawn_ = false;
  bool settingsDrawn_ = false;
  bool touchTestDrawn_ = false;
  bool wifiDrawn_ = false;
  bool wifiPassDrawn_ = false;
  bool singrehLayoutDrawn_ = false;
  bool astroLayoutDrawn_ = false;
  bool statusLayoutDrawn_ = false;
  bool reservLayoutDrawn_ = false;

  uint32_t lastUiRenderMs_ = 0;
  uint32_t lastTouchTestRenderMs_ = 0;
  int lastHeaderWifiState_ = -1;
  bool financeCacheValid_ = false;
  String lastCardValue_[dashboard::CHART_COUNT];
  String lastCardLow_[dashboard::CHART_COUNT];
  String lastCardHigh_[dashboard::CHART_COUNT];

  int lastClockSecond_ = -1;

  // weather cache
  String lastWeatherFooter_;
  String lastWeatherClock_;
  String lastWeatherHeroTemp_;
  String lastWeatherHeroCond_;
  String lastWeatherHeroFeels_;
  String lastWeatherMetric_[6];
  String lastWeatherLine1_;
  String lastWeatherLine2_;
  int lastWeatherIconCode_ = -1;

  // singreh cache
  String lastSingrehHeaderClock_;
  String lastSingrehHero1_;
  String lastSingrehHero2_;
  String lastSingrehHero3_;
  String lastSingrehMetric_[6];
  String lastSingrehFooter_;

  // astro cache
  String lastAstroClock_;
  String lastAstroMoon1_;
  String lastAstroMoon2_;
  String lastAstroSun_;
  String lastAstroTw1_;
  String lastAstroTw2_;
  String lastAstroTw3_;
  String lastAstroPlanet_[5];
  String lastAstroEvent_[5];
  String lastAstroFooter_;

  // status cache
  String lastStatusHeader_;
  String lastStatusUptime_;
  String lastStatusWifi_;
  String lastStatusMem_;
  String lastStatusSys_;
  String lastStatusStorage_;
  String lastStatusApi_[5];
  String lastStatusFooter_;
  String lastStatusLine8_;
  String lastStatusLine9_;
  String lastStatusLine10_;
  String lastStatusFail_;

  // reservatorios cache
  String lastReservHeader_;
  String lastReservHero_;
  String lastReservLine_[8];
  String lastReservLine2_[8];
  String lastReservFooter_;

  // Wi‑Fi wizard state
  bool wifiWizardActive_ = false;
  int16_t wifiScanCount_ = -1;
  uint32_t wifiScanStartMs_ = 0;
  int wifiScanPage_ = 0;
  int wifiSelectedIndex_ = -1;
  String wifiSelectedSsid_;
  uint8_t wifiSelectedEnc_ = 0;
  String wifiPassInput_;
  bool wifiKbShift_ = false;
  bool wifiKbSymbols_ = false;
  String wifiUiMsg_;
  uint32_t wifiUiMsgMs_ = 0;
  bool wifiConnecting_ = false;
  uint32_t wifiConnectStartMs_ = 0;
  uint32_t wifiConnectLastUiMs_ = 0;

  // --- Helpers ---
  static bool pointInRect(int x, int y, const dashboard::Rect &r);
  static bool pointInRectPad(int x, int y, const dashboard::Rect &r, int padPx);

  dashboard::Rect menuButtonRect();
  dashboard::Rect heroCardRect();
  dashboard::Rect gridCardRect(int col, int row);
  dashboard::Rect dashboardCardRectByIndex(int idx1to7);

  void switchToMenu();
  void switchToFinanceHome();
  void switchToChart();
  void switchToWeather();
  void switchToSingreh();
  void switchToAstro();
  void switchToStatus();
  void switchToReservatorios();
  void switchToSettings();
  void switchToTouchTest();
  void switchToWifi();
  void switchToWifiPass(int scanIndex);

  // Touch
  void handleTouchInput();
  bool readTouchPoint(uint16_t &x, uint16_t &y);

  void touchCalibrateWizard(bool force);
  bool touchCaptureCalibrationPoint(int sx, int sy, uint16_t &outRx, uint16_t &outRy);
  void touchDrawCrosshair(int x, int y);

  // Screens draw/render/handlers
  void drawMenuScreen();
  void handleMenuTouch(int x, int y);

  void drawSettingsScreen();
  void handleSettingsTouch(int x, int y);

  void drawFinanceLayout();
  void renderValuesOnly();
  void handleHomeTouch(int x, int y);

  void renderChartScreen();

  void drawWeatherLayout();
  void renderWeatherDynamic();
  void handleWeatherTouch(int x, int y);

  void drawTouchTestScreen();
  void renderTouchTestDynamic();
  void handleTouchTestTouch(int x, int y);

  void drawWifiScreen();
  void wifiLoop();
  void handleWifiTouch(int x, int y);
  void startWifiScan(bool force);
  void drawWifiPassScreen();
  void handleWifiPassTouch(int x, int y);
  void wifiConnectSelectedStart();
  void wifiConnectSelectedPoll();

  void drawSingrehLayout();
  void renderSingrehDynamic();
  void handleSingrehTouch(int x, int y);
  dashboard::Rect singrehMenuHitRect();
  dashboard::Rect singrehNextButtonRect();

  void drawAstroLayout();
  void renderAstroDynamic();
  void handleAstroTouch(int x, int y);

  void drawStatusScreenFull();
  void renderStatusScreenPartial();
  void handleStatusTouch(int x, int y);

  void drawReservatoriosFull();
  void renderReservatoriosPartial();
  void handleReservTouch(int x, int y);

  // UI primitives
  static void drawGearIcon(TFT_eSPI &tft, int cx, int cy, uint16_t fg, uint16_t bg);

  // Commands
  void sendCommand(dashboard::CommandType type, int32_t arg = 0);
};

}  // namespace dashboard::ui
