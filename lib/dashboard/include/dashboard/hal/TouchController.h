#pragma once

#include <Arduino.h>
#include <Preferences.h>

namespace dashboard::hal {

struct TouchMap {
  bool valid = false;
  float a = 0.0f;
  float b = 0.0f;
  float c = 0.0f;
  float d = 0.0f;
  float e = 0.0f;
  float f = 0.0f;
  uint16_t screenW = 0;
  uint16_t screenH = 0;
};

class TouchController {
 public:
  void begin();

  bool readRaw(uint16_t &rx, uint16_t &ry);
  bool mapRawToScreen(uint16_t rx, uint16_t ry, uint16_t &x, uint16_t &y, int screenW,
                      int screenH) const;
  bool readPoint(uint16_t &x, uint16_t &y, int screenW, int screenH);

  bool loadMapFromNvs(int screenW, int screenH);
  void saveMapToNvs(int screenW, int screenH);
  void clearMap();

  const TouchMap &map() const { return map_; }
  void setMap(const TouchMap &m) { map_ = m; }
  bool hasValidMap() const { return map_.valid; }

  int lastZ() const { return lastZ_; }

  static bool computeMap3pt(const uint16_t rx[3], const uint16_t ry[3], const int sx[3],
                            const int sy[3], int screenW, int screenH, TouchMap &out);
  static bool applyMap(const TouchMap &m, uint16_t rx, uint16_t ry, uint16_t &x, uint16_t &y,
                       int screenW, int screenH);

 private:
  static constexpr uint32_t kTouchMapVersion = 1;
  static constexpr uint16_t kZThreshold = 120;
  static constexpr uint16_t kRawSpreadMax = 180;

  TouchMap map_ = {};
  int lastZ_ = 0;

  uint16_t readRawChannel(uint8_t command) const;
};

}  // namespace dashboard::hal

