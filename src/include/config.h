// EdgeLink — centralized build-time configuration.
//
// Every tunable constant lives here so wiring, fieldbus, network and timing
// settings have a single home. These are compile-time defaults: the firmware
// does not change them at runtime.
//
// The serial identifier and MQTT topics in this file are part of the
// automated simulation contract (see test/*.scenario.yaml). Keep them stable.
#pragma once

#include <Arduino.h>

namespace config {

// ------------------------------------------------------------------ wiring ---

constexpr int PIN_METER_RX = 18;  // ESP32 receives <- meter TX
constexpr int PIN_METER_TX = 17;  // ESP32 transmits -> meter RX
constexpr int PIN_I2C_SDA = 8;
constexpr int PIN_I2C_SCL = 9;
constexpr int PIN_STATUS_LED = 2;

// ---------------------------------------------------------------- fieldbus ---

constexpr uint32_t METER_BAUD = 9600;
constexpr uint8_t METER_SLAVE_ID = 1;
constexpr uint16_t METER_REG_BASE = 0;
constexpr uint16_t METER_REG_COUNT = 8;
constexpr uint32_t METER_RESPONSE_TIMEOUT_MS = 300;

constexpr uint32_t POLL_INTERVAL_MS = 1000;
constexpr uint8_t POLL_RETRIES = 3;
constexpr uint32_t RETRY_BACKOFF_MS = 50;

// ----------------------------------------------------------------- network ---

constexpr const char *WIFI_SSID = "Wokwi-GUEST";
constexpr const char *WIFI_PASSWORD = "";
constexpr int WIFI_CHANNEL = 6;  // Wokwi's gateway only listens on channel 6
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;

constexpr const char *MQTT_HOST = "broker.hivemq.com";
constexpr uint16_t MQTT_PORT = 1883;
constexpr const char *MQTT_TOPIC = "rnalbuga/gateway/meter1/telemetry";
constexpr const char *MQTT_STATUS_TOPIC = "rnalbuga/gateway/meter1/status";
constexpr uint16_t MQTT_BUFFER_SIZE = 512;

// How long the network task waits before retrying a failed Wi-Fi or broker
// connection. Long enough not to hammer the broker, short enough to recover
// quickly once the link comes back.
constexpr uint32_t NET_RETRY_DELAY_MS = 5000;

// ----------------------------------------------------------------- runtime ---

constexpr uint32_t WDT_TIMEOUT_S = 10;
constexpr uint32_t UI_REFRESH_MS = 500;
constexpr uint32_t QUEUE_WAIT_MS = 500;
constexpr uint32_t MUTEX_WAIT_MS = 50;
constexpr UBaseType_t SAMPLE_QUEUE_LENGTH = 16;

// ------------------------------------------------------------- task layout ---

constexpr uint32_t POLL_TASK_STACK = 4096;
constexpr uint32_t NET_TASK_STACK = 8192;
constexpr uint32_t UI_TASK_STACK = 4096;

constexpr UBaseType_t POLL_TASK_PRIORITY = 3;
constexpr UBaseType_t NET_TASK_PRIORITY = 2;
constexpr UBaseType_t UI_TASK_PRIORITY = 1;

// Fieldbus timing lives on core 0, away from the Wi-Fi stack on core 1.
constexpr BaseType_t POLL_TASK_CORE = 0;
constexpr BaseType_t NET_TASK_CORE = 1;
constexpr BaseType_t UI_TASK_CORE = 1;

// ---------------------------------------------------------------- identity ---

constexpr const char *PRODUCT_NAME = "EdgeLink";

// Stable serial identifier: the simulation scenarios wait for this exact line,
// so it is kept unchanged even though the product name is EdgeLink.
constexpr const char *SERIAL_BOOT_ID = "BOOT modbus-mqtt-gateway";

constexpr const char *NVS_NAMESPACE = "gateway";

}  // namespace config
