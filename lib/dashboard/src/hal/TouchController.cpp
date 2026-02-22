#include "dashboard/hal/TouchController.h"

#include <math.h>

#include "dashboard/core/Pins.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace dashboard::hal {

void TouchController::begin() {
  pinMode(dashboard::pins::TOUCH_CS_PIN, OUTPUT);
  digitalWrite(dashboard::pins::TOUCH_CS_PIN, HIGH);

  pinMode(dashboard::pins::TOUCH_SCLK_PIN, OUTPUT);
  digitalWrite(dashboard::pins::TOUCH_SCLK_PIN, LOW);
  pinMode(dashboard::pins::TOUCH_MOSI_PIN, OUTPUT);
  digitalWrite(dashboard::pins::TOUCH_MOSI_PIN, LOW);
  pinMode(dashboard::pins::TOUCH_MISO_PIN, INPUT);
  pinMode(dashboard::pins::TOUCH_IRQ_PIN, INPUT);
}

uint16_t TouchController::readRawChannel(uint8_t command) const {
  digitalWrite(dashboard::pins::TOUCH_CS_PIN, LOW);

  for (int i = 7; i >= 0; --i) {
    digitalWrite(dashboard::pins::TOUCH_MOSI_PIN, (command >> i) & 0x01);
    digitalWrite(dashboard::pins::TOUCH_SCLK_PIN, HIGH);
    digitalWrite(dashboard::pins::TOUCH_SCLK_PIN, LOW);
  }

  uint16_t v = 0;
  for (int i = 0; i < 16; ++i) {
    digitalWrite(dashboard::pins::TOUCH_SCLK_PIN, HIGH);
    v = (v << 1) | (digitalRead(dashboard::pins::TOUCH_MISO_PIN) ? 1 : 0);
    digitalWrite(dashboard::pins::TOUCH_SCLK_PIN, LOW);
  }

  digitalWrite(dashboard::pins::TOUCH_CS_PIN, HIGH);
  return (v >> 3) & 0x0FFF;
}

bool TouchController::readRaw(uint16_t &rx, uint16_t &ry) {
  uint16_t z1 = readRawChannel(0xB0);
  uint16_t z2 = readRawChannel(0xC0);
  int z = (int)z1 + 4095 - (int)z2;
  lastZ_ = z;
  if (z < (int)kZThreshold) return false;

  for (int attempt = 0; attempt < 2; ++attempt) {
    uint16_t sx[7], sy[7];
    for (int i = 0; i < 7; ++i) {
      sx[i] = readRawChannel(0xD0);
      sy[i] = readRawChannel(0x90);
    }

    for (int i = 1; i < 7; ++i) {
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

    rx = sx[3];
    ry = sy[3];

    // Usa faixa "interna" (descarta extremos) para tolerar 1 amostra ruim.
    if ((sx[5] - sx[1]) > kRawSpreadMax || (sy[5] - sy[1]) > kRawSpreadMax) {
      vTaskDelay(pdMS_TO_TICKS(2));
      continue;
    }

    if (rx < 20 || rx > 4090 || ry < 20 || ry > 4090) {
      vTaskDelay(pdMS_TO_TICKS(2));
      continue;
    }

    return true;
  }

  return false;
}

bool TouchController::applyMap(const TouchMap &m, uint16_t rx, uint16_t ry, uint16_t &x, uint16_t &y,
                              int screenW, int screenH) {
  if (!m.valid) return false;
  float fx = m.a * (float)rx + m.b * (float)ry + m.c;
  float fy = m.d * (float)rx + m.e * (float)ry + m.f;
  int ix = (int)lroundf(fx);
  int iy = (int)lroundf(fy);
  if (ix < 0) ix = 0;
  if (iy < 0) iy = 0;
  if (ix >= screenW) ix = screenW - 1;
  if (iy >= screenH) iy = screenH - 1;
  x = (uint16_t)ix;
  y = (uint16_t)iy;
  return true;
}

bool TouchController::mapRawToScreen(uint16_t rx, uint16_t ry, uint16_t &x, uint16_t &y, int screenW,
                                     int screenH) const {
  if (map_.valid) return applyMap(map_, rx, ry, x, y, screenW, screenH);

  // Fallback (antes da calibração)
  const int rawXMin = 250, rawXMax = 3850, rawYMin = 220, rawYMax = 3800;
  long mx = ::map((long)ry, rawYMin, rawYMax, 0, screenW - 1);
  long my = ::map((long)rx, rawXMin, rawXMax, screenH - 1, 0);
  if (mx < 0) mx = 0;
  if (mx >= screenW) mx = screenW - 1;
  if (my < 0) my = 0;
  if (my >= screenH) my = screenH - 1;
  x = (uint16_t)mx;
  y = (uint16_t)my;
  return true;
}

bool TouchController::readPoint(uint16_t &x, uint16_t &y, int screenW, int screenH) {
  uint16_t rx = 0, ry = 0;
  if (!readRaw(rx, ry)) return false;
  return mapRawToScreen(rx, ry, x, y, screenW, screenH);
}

bool TouchController::loadMapFromNvs(int screenW, int screenH) {
  map_.valid = false;

  Preferences prefs;
  prefs.begin("touchmap", true);
  uint32_t v = prefs.getUInt("v", 0);
  bool ok = prefs.getBool("ok", false);
  if (v != kTouchMapVersion || !ok) {
    prefs.end();
    return false;
  }
  map_.a = prefs.getFloat("a", 0.0f);
  map_.b = prefs.getFloat("b", 0.0f);
  map_.c = prefs.getFloat("c", 0.0f);
  map_.d = prefs.getFloat("d", 0.0f);
  map_.e = prefs.getFloat("e", 0.0f);
  map_.f = prefs.getFloat("f", 0.0f);
  map_.screenW = prefs.getUShort("w", 0);
  map_.screenH = prefs.getUShort("h", 0);
  prefs.end();

  if (map_.screenW != (uint16_t)screenW || map_.screenH != (uint16_t)screenH) return false;
  map_.valid = true;
  return true;
}

void TouchController::saveMapToNvs(int screenW, int screenH) {
  Preferences prefs;
  prefs.begin("touchmap", false);
  prefs.putUInt("v", kTouchMapVersion);
  prefs.putBool("ok", map_.valid);
  prefs.putFloat("a", map_.a);
  prefs.putFloat("b", map_.b);
  prefs.putFloat("c", map_.c);
  prefs.putFloat("d", map_.d);
  prefs.putFloat("e", map_.e);
  prefs.putFloat("f", map_.f);
  prefs.putUShort("w", (uint16_t)screenW);
  prefs.putUShort("h", (uint16_t)screenH);
  prefs.end();
}

void TouchController::clearMap() {
  Preferences prefs;
  prefs.begin("touchmap", false);
  prefs.clear();
  prefs.end();
  map_.valid = false;
}

bool TouchController::computeMap3pt(const uint16_t rx[3], const uint16_t ry[3], const int sx[3],
                                    const int sy[3], int screenW, int screenH, TouchMap &out) {
  float x1 = (float)rx[0], y1 = (float)ry[0];
  float x2 = (float)rx[1], y2 = (float)ry[1];
  float x3 = (float)rx[2], y3 = (float)ry[2];
  float denom = x1 * (y2 - y3) + x2 * (y3 - y1) + x3 * (y1 - y2);
  if (fabsf(denom) < 0.0001f) return false;

  float sx1 = (float)sx[0], sx2 = (float)sx[1], sx3 = (float)sx[2];
  float sy1 = (float)sy[0], sy2 = (float)sy[1], sy3 = (float)sy[2];

  out.a = (sx1 * (y2 - y3) + sx2 * (y3 - y1) + sx3 * (y1 - y2)) / denom;
  out.b = (sx1 * (x3 - x2) + sx2 * (x1 - x3) + sx3 * (x2 - x1)) / denom;
  out.c = (sx1 * (x2 * y3 - x3 * y2) + sx2 * (x3 * y1 - x1 * y3) + sx3 * (x1 * y2 - x2 * y1)) /
          denom;

  out.d = (sy1 * (y2 - y3) + sy2 * (y3 - y1) + sy3 * (y1 - y2)) / denom;
  out.e = (sy1 * (x3 - x2) + sy2 * (x1 - x3) + sy3 * (x2 - x1)) / denom;
  out.f = (sy1 * (x2 * y3 - x3 * y2) + sy2 * (x3 * y1 - x1 * y3) + sy3 * (x1 * y2 - x2 * y1)) /
          denom;

  out.screenW = (uint16_t)screenW;
  out.screenH = (uint16_t)screenH;
  out.valid = true;
  return true;
}

}  // namespace dashboard::hal
