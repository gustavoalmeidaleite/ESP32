#pragma once

#include <Arduino.h>

#include "dashboard/core/DataStore.h"
#include "dashboard/core/Types.h"

namespace dashboard::services {

class HttpClient {
 public:
  explicit HttpClient(dashboard::DataStore &store) : store_(store) {}

  bool getJson(const String &url, String &payload, String &errOut);
  bool getJsonPlain(const String &url, String &payload, String &errOut);

 private:
  dashboard::DataStore &store_;

  static dashboard::ApiEndpointId endpointFromUrl(const String &url);
  static const char *endpointShortName(dashboard::ApiEndpointId id);
};

}  // namespace dashboard::services

