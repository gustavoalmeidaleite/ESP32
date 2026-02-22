#pragma once

#include <Arduino.h>

#include "dashboard/core/DataStore.h"

namespace dashboard::domain {

class ReservatoriosFetcher {
 public:
  explicit ReservatoriosFetcher(dashboard::DataStore &store) : store_(store) {}

  bool fetch(String &errOut);

 private:
  dashboard::DataStore &store_;
};

}  // namespace dashboard::domain

