// EdgeLink — Wi-Fi and MQTT service.
#pragma once

#include <Arduino.h>

namespace communication {

// Configures the MQTT client. Called once during gateway startup.
void begin();

// FreeRTOS task: keeps Wi-Fi and the broker connection alive, and publishes
// every sample that arrives from the meter task.
void netTask(void *arg);

}  // namespace communication
