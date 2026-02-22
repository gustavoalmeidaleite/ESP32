#pragma once

namespace dashboard::pins {

// Hardware pins (touch is bit-banged XPT2046 on these boards)
static constexpr int TFT_BL_PIN = 21;
static constexpr int TOUCH_CS_PIN = 33;
static constexpr int SD_CS_PIN = 5;
static constexpr int TOUCH_SCLK_PIN = 25;
static constexpr int TOUCH_MISO_PIN = 39;
static constexpr int TOUCH_MOSI_PIN = 32;
static constexpr int TOUCH_IRQ_PIN = 36;

}  // namespace dashboard::pins
