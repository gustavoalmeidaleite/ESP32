#include <Arduino.h>

#include "dashboard/App.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void setup() {
  static dashboard::App app;
  app.begin();
}

void loop() {
  // Toda a lógica roda em Tasks do FreeRTOS (ver `dashboard::App`).
  vTaskDelay(pdMS_TO_TICKS(1000));
}

