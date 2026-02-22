#pragma once

#include <stdint.h>

namespace dashboard {

enum class CommandType : uint8_t {
  None = 0,
  WifiConfigChanged = 1,
  SingrehNextStation = 2,
  SingrehForceRefresh = 3,
};

struct AppCommand {
  CommandType type = CommandType::None;
  int32_t arg = 0;
};

}  // namespace dashboard

