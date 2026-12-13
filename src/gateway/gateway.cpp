#include "gateway/gateway.h"

#include <Preferences.h>
#include <esp_task_wdt.h>

#include "communication/mqtt_service.h"
#include "config.h"
#include "display/display.h"
#include "meter/meter.h"

namespace gateway {

SharedState state;

void publishLatest(const MeterSample &sample) {
  if (xSemaphoreTake(state.latestMutex, pdMS_TO_TICKS(config::MUTEX_WAIT_MS)) ==
      pdTRUE) {
    state.latestSample = sample;
    xSemaphoreGive(state.latestMutex);
  }
}

bool copyLatest(MeterSample &out, uint32_t timeoutMs) {
  if (xSemaphoreTake(state.latestMutex, pdMS_TO_TICKS(timeoutMs)) != pdTRUE) {
    return false;
  }
  out = state.latestSample;
  xSemaphoreGive(state.latestMutex);
  return true;
}

namespace {

void initStatusLed() {
  pinMode(config::PIN_STATUS_LED, OUTPUT);
  digitalWrite(config::PIN_STATUS_LED, LOW);
}

// The boot counter proves NVS survives a reset and gives field support a
// cheap way to tell a reboot from a hang.
void logBootCount() {
  Preferences prefs;
  prefs.begin(config::NVS_NAMESPACE, false);
  uint32_t boots = prefs.getUInt("boots", 0) + 1;
  prefs.putUInt("boots", boots);
  Serial.printf("NVS boots=%lu\n", (unsigned long)boots);
}

void initSharedResources() {
  state.sampleQueue =
      xQueueCreate(config::SAMPLE_QUEUE_LENGTH, sizeof(MeterSample));
  state.latestMutex = xSemaphoreCreateMutex();
  state.latestSample.valid = false;
}

void startTasks() {
  xTaskCreatePinnedToCore(meter::pollTask, "poll", config::POLL_TASK_STACK,
                          nullptr, config::POLL_TASK_PRIORITY, nullptr,
                          config::POLL_TASK_CORE);
  xTaskCreatePinnedToCore(communication::netTask, "net",
                          config::NET_TASK_STACK, nullptr,
                          config::NET_TASK_PRIORITY, nullptr,
                          config::NET_TASK_CORE);
  xTaskCreatePinnedToCore(display::uiTask, "ui", config::UI_TASK_STACK,
                          nullptr, config::UI_TASK_PRIORITY, nullptr,
                          config::UI_TASK_CORE);
}

}  // namespace

void begin() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.printf("%s gateway starting\n", config::PRODUCT_NAME);
  Serial.println(config::SERIAL_BOOT_ID);

  initStatusLed();
  logBootCount();

  state.displayReady = display::begin();
  meter::begin();
  communication::begin();

  initSharedResources();

  // The watchdog catches a task that stops feeding it; the poll task is the
  // one that registers, because it is the task that must never stall.
  esp_task_wdt_init(config::WDT_TIMEOUT_S, true);

  startTasks();
}

}  // namespace gateway
