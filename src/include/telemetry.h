// EdgeLink — telemetry data structures shared by the meter, network and
// display modules.
#pragma once

#include <Arduino.h>

// One decoded meter reading.
//
// Values keep the meter's fixed-point scaling so the firmware never needs
// floating point to store or queue a sample; conversion to engineering units
// happens only when a value is printed or rendered.
struct MeterSample {
  uint16_t voltage_dV;       // volts x10
  uint16_t current_dA;       // amps x10
  uint32_t power_W;          // watts
  uint16_t frequency_dHz;    // hertz x10
  uint16_t powerFactor_pct;  // power factor x100
  uint32_t energy_Wh;        // watt-hours
  uint32_t sequence;         // poll counter, starts at 1
  bool valid;                // false until the first successful poll
};
