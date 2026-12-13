// EdgeLink — OLED initialization and rendering.
#pragma once

#include <Arduino.h>

namespace display {

// Initializes I2C and the SSD1306 panel. Returns true when the panel answered.
bool begin();

// FreeRTOS task: renders the latest sample and the link status.
void uiTask(void *arg);

}  // namespace display
