#include "communication/mqtt_service.h"

#include <PubSubClient.h>
#include <WiFi.h>

#include "config.h"
#include "gateway/gateway.h"
#include "telemetry.h"

namespace communication {
namespace {

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

bool ensureWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }

  if (gateway::state.networkUp) {
    Serial.println("WIFI LOST");
  }
  Serial.println("WIFI CONNECTING");
  WiFi.mode(WIFI_STA);
  WiFi.begin(config::WIFI_SSID, config::WIFI_PASSWORD, config::WIFI_CHANNEL);

  uint32_t deadline = millis() + config::WIFI_CONNECT_TIMEOUT_MS;
  while (WiFi.status() != WL_CONNECTED && (int32_t)(millis() - deadline) < 0) {
    vTaskDelay(pdMS_TO_TICKS(200));
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WIFI FAIL");
    return false;
  }
  Serial.print("WIFI OK ip=");
  Serial.println(WiFi.localIP());
  return true;
}

bool ensureMqtt() {
  if (mqtt.connected()) {
    return true;
  }

  if (gateway::state.networkUp) {
    Serial.println("MQTT LOST");
  }
  String clientId = "gw-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  Serial.println("MQTT CONNECTING");
  if (mqtt.connect(clientId.c_str(), config::MQTT_STATUS_TOPIC, 0, true,
                   "offline")) {
    mqtt.publish(config::MQTT_STATUS_TOPIC, "online", true);
    Serial.println("MQTT OK");
    return true;
  }
  Serial.printf("MQTT FAIL rc=%d\n", mqtt.state());
  return false;
}

// Builds the JSON payload for one sample. The error and drop counters travel
// with the measurement so a dashboard can see link health without a second
// topic.
int formatPayload(char *out, size_t size, const MeterSample &sample) {
  return snprintf(
      out, size,
      "{\"seq\":%lu,\"voltage\":%.1f,\"current\":%.1f,\"power\":%lu,"
      "\"frequency\":%.1f,\"pf\":%.2f,\"energy_wh\":%lu,\"errors\":%lu,"
      "\"dropped\":%lu}",
      (unsigned long)sample.sequence, sample.voltage_dV / 10.0,
      sample.current_dA / 10.0, (unsigned long)sample.power_W,
      sample.frequency_dHz / 10.0, sample.powerFactor_pct / 100.0,
      (unsigned long)sample.energy_Wh,
      (unsigned long)gateway::state.totalErrors,
      (unsigned long)gateway::state.droppedSamples);
}

void publishSample(const MeterSample &sample) {
  char payload[256];
  int len = formatPayload(payload, sizeof(payload), sample);

  if (len > 0 && mqtt.publish(config::MQTT_TOPIC, payload)) {
    Serial.printf("PUB %s %d bytes\n", config::MQTT_TOPIC, len);
  } else {
    Serial.printf("PUB FAIL rc=%d\n", mqtt.state());
  }
}

}  // namespace

void begin() {
  mqtt.setServer(config::MQTT_HOST, config::MQTT_PORT);
  mqtt.setBufferSize(config::MQTT_BUFFER_SIZE);
}

void netTask(void *) {
  MeterSample sample;
  for (;;) {
    if (!ensureWifi()) {
      gateway::state.networkUp = false;
      vTaskDelay(pdMS_TO_TICKS(config::NET_RETRY_DELAY_MS));
      continue;
    }
    if (!ensureMqtt()) {
      gateway::state.networkUp = false;
      vTaskDelay(pdMS_TO_TICKS(config::NET_RETRY_DELAY_MS));
      continue;
    }
    gateway::state.networkUp = true;
    mqtt.loop();

    if (xQueueReceive(gateway::state.sampleQueue, &sample,
                      pdMS_TO_TICKS(config::QUEUE_WAIT_MS)) == pdTRUE) {
      publishSample(sample);
    }
  }
}

}  // namespace communication
