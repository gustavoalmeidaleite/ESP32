#pragma once

#include <Arduino.h>
#include <esp_log.h>

// Lightweight logging wrapper.
//
// Control verbosity with build flags, e.g.:
// -D DASH_LOG_LEVEL=ESP_LOG_INFO
// -D DASH_LOG_LEVEL=ESP_LOG_NONE

#ifndef DASH_LOG_TAG
#define DASH_LOG_TAG "dashboard"
#endif

#ifndef DASH_LOG_LEVEL
#define DASH_LOG_LEVEL ESP_LOG_INFO
#endif

#if DASH_LOG_LEVEL == ESP_LOG_NONE
#define DLOGE(...) do { } while (0)
#define DLOGW(...) do { } while (0)
#define DLOGI(...) do { } while (0)
#define DLOGD(...) do { } while (0)
#else
#define DLOGE(...) ESP_LOG_LEVEL_LOCAL(ESP_LOG_ERROR, DASH_LOG_TAG, __VA_ARGS__)
#define DLOGW(...) ESP_LOG_LEVEL_LOCAL(ESP_LOG_WARN, DASH_LOG_TAG, __VA_ARGS__)
#define DLOGI(...) ESP_LOG_LEVEL_LOCAL(ESP_LOG_INFO, DASH_LOG_TAG, __VA_ARGS__)
#define DLOGD(...) ESP_LOG_LEVEL_LOCAL(ESP_LOG_DEBUG, DASH_LOG_TAG, __VA_ARGS__)
#endif

