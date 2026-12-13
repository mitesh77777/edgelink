#include "display/display.h"

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include "config.h"
#include "gateway/gateway.h"
#include "telemetry.h"

namespace display {
namespace {

Adafruit_SSD1306 oled(128, 64, &Wire, -1);

// Inverted title bar. The dot on the right is filled while the meter is
// answering and hollow while the fieldbus is down.
void drawHeader(bool meterUp) {
  oled.fillRect(0, 0, 128, 12, SSD1306_WHITE);
  oled.setTextColor(SSD1306_BLACK);
  oled.setTextSize(1);
  oled.setCursor(3, 2);
  oled.print(config::PRODUCT_NAME);

  if (meterUp) {
    oled.fillCircle(120, 6, 3, SSD1306_BLACK);
  } else {
    oled.drawCircle(120, 6, 3, SSD1306_BLACK);
  }
  oled.setTextColor(SSD1306_WHITE);
}

void drawWaiting() {
  oled.setCursor(0, 24);
  oled.print("waiting for meter");
}

// Electrical measurements. Rows are 8 px apart except the power value, which
// is drawn at text size 2 so it reads from a distance.
void drawMeasurements(const MeterSample &sample) {
  oled.setCursor(0, 13);
  oled.printf("%.1f V   %.1f A", sample.voltage_dV / 10.0,
              sample.current_dA / 10.0);

  oled.setTextSize(2);
  oled.setCursor(0, 22);
  oled.printf("%lu W", (unsigned long)sample.power_W);
  oled.setTextSize(1);

  oled.setCursor(0, 39);
  oled.printf("%.1f Hz  PF %.2f", sample.frequency_dHz / 10.0,
              sample.powerFactor_pct / 100.0);

  oled.setCursor(0, 48);
  oled.printf("E %lu Wh  d:%lu", (unsigned long)sample.energy_Wh,
              (unsigned long)gateway::state.droppedSamples);
}

// Bottom line: fieldbus state, broker state and the accumulated error count.
void drawLinkStatus() {
  bool meterUp = gateway::state.consecutiveFailures == 0;
  bool netUp = gateway::state.networkUp;

  oled.setCursor(0, 56);
  oled.printf("MTR %s NET %s e:%lu", meterUp ? "OK" : "DOWN",
              netUp ? "OK" : "--",
              (unsigned long)gateway::state.totalErrors);
}

}  // namespace

bool begin() {
  Wire.begin(config::PIN_I2C_SDA, config::PIN_I2C_SCL);

  if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED FAIL");
    return false;
  }

  oled.clearDisplay();
  oled.display();
  Serial.println("OLED OK");
  return true;
}

void uiTask(void *) {
  MeterSample sample;

  for (;;) {
    if (gateway::state.displayReady &&
        gateway::copyLatest(sample, config::MUTEX_WAIT_MS)) {
      oled.clearDisplay();
      oled.setTextColor(SSD1306_WHITE);
      oled.setTextSize(1);

      drawHeader(gateway::state.consecutiveFailures == 0);
      if (sample.valid) {
        drawMeasurements(sample);
      } else {
        drawWaiting();
      }
      drawLinkStatus();

      oled.display();
    }
    vTaskDelay(pdMS_TO_TICKS(config::UI_REFRESH_MS));
  }
}

}  // namespace display
