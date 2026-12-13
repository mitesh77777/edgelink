// EdgeLink — Industrial IoT Communication Gateway.
//
// Application entry point. The gateway module owns initialization, the shared
// resources and the FreeRTOS task layout; this file only connects the Arduino
// runtime to it.

#include <Arduino.h>

#include "gateway/gateway.h"

void setup() { gateway::begin(); }

void loop() {
  // All work happens in the FreeRTOS tasks, so the Arduino loop stays idle.
  vTaskDelay(pdMS_TO_TICKS(1000));
}
