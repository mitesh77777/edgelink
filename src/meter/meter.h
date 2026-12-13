// EdgeLink — meter polling, measurement decoding and retries.
#pragma once

#include <Arduino.h>

namespace meter {

// Opens the RS-485 UART used to talk to the energy meter.
void begin();

// FreeRTOS task: polls the meter once per interval, decodes the register
// block and hands the sample to the rest of the gateway.
void pollTask(void *arg);

}  // namespace meter
