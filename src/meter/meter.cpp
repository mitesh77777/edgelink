#include "meter/meter.h"

#include <esp_task_wdt.h>

#include "communication/modbus_rtu.h"
#include "config.h"
#include "gateway/gateway.h"
#include "telemetry.h"

namespace meter {
namespace {

// The poll task is the only writer to the fieldbus, so one master instance is
// enough and no bus locking is needed.
ModbusRtuMaster bus(Serial1, config::METER_BAUD,
                    config::METER_RESPONSE_TIMEOUT_MS);

// Input register map (function 0x04), big-endian 16-bit words:
//   0      voltage        V   x10
//   1      current        A   x10
//   2..3   active power   W   (u32, high word first)
//   4      frequency      Hz  x10
//   5      power factor       x100
//   6..7   active energy  Wh  (u32, high word first)
void decodeSample(const uint16_t *regs, MeterSample &out) {
  out.voltage_dV = regs[0];
  out.current_dA = regs[1];
  out.power_W = ((uint32_t)regs[2] << 16) | regs[3];
  out.frequency_dHz = regs[4];
  out.powerFactor_pct = regs[5];
  out.energy_Wh = ((uint32_t)regs[6] << 16) | regs[7];
  out.valid = true;
}

// Reads the register block, retrying a few times before giving up. `attempts`
// ends up holding the zero-based attempt index that succeeded (0 = first try),
// which is reported as `retries=`.
MbResult readWithRetries(uint16_t *regs, uint8_t &attempts) {
  MbResult result = MbResult::Timeout;
  for (attempts = 0; attempts < config::POLL_RETRIES; attempts++) {
    result = bus.readInputRegisters(config::METER_SLAVE_ID,
                                    config::METER_REG_BASE,
                                    config::METER_REG_COUNT, regs);
    if (result == MbResult::Ok) {
      break;
    }
    // Back off before retrying so a confused slave can resynchronise.
    vTaskDelay(pdMS_TO_TICKS(config::RETRY_BACKOFF_MS));
  }
  return result;
}

void reportFailure(MbResult result) {
  if (result == MbResult::Exception) {
    Serial.printf("METER FAIL reason=EXCEPTION code=0x%02X streak=%lu\n",
                  bus.lastExceptionCode(),
                  (unsigned long)gateway::state.consecutiveFailures);
  } else {
    Serial.printf("METER FAIL reason=%s streak=%lu\n", mbResultName(result),
                  (unsigned long)gateway::state.consecutiveFailures);
  }
}

}  // namespace

void begin() { bus.begin(config::PIN_METER_RX, config::PIN_METER_TX); }

void pollTask(void *) {
  esp_task_wdt_add(nullptr);

  uint16_t regs[config::METER_REG_COUNT];
  uint32_t sequence = 0;
  TickType_t lastWake = xTaskGetTickCount();

  for (;;) {
    esp_task_wdt_reset();

    uint8_t attempts = 0;
    MbResult result = readWithRetries(regs, attempts);
    gateway::state.totalPolls++;

    if (result == MbResult::Ok) {
      MeterSample sample = {};
      decodeSample(regs, sample);
      sample.sequence = ++sequence;
      gateway::state.consecutiveFailures = 0;

      gateway::publishLatest(sample);

      // Drop the sample rather than block the bus if the network is wedged.
      if (xQueueSend(gateway::state.sampleQueue, &sample, 0) != pdTRUE) {
        gateway::state.droppedSamples++;
        Serial.printf("QUEUE DROP dropped=%lu\n",
                      (unsigned long)gateway::state.droppedSamples);
      }

      Serial.printf("METER OK seq=%lu V=%.1f I=%.1f P=%lu E=%lu retries=%u\n",
                    (unsigned long)sample.sequence, sample.voltage_dV / 10.0,
                    sample.current_dA / 10.0, (unsigned long)sample.power_W,
                    (unsigned long)sample.energy_Wh, attempts);
    } else {
      gateway::state.consecutiveFailures++;
      gateway::state.totalErrors++;
      reportFailure(result);
    }

    digitalWrite(config::PIN_STATUS_LED,
                 gateway::state.consecutiveFailures == 0 ? HIGH : LOW);
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(config::POLL_INTERVAL_MS));
  }
}

}  // namespace meter
