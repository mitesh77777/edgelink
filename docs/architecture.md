# Architecture

EdgeLink is a small firmware with three FreeRTOS tasks and four source
modules. The goal of the structure is that each module has one job and the
dependencies point in one direction: `gateway` starts everything, `meter` and
`communication` exchange samples through the gateway's shared state, and
`display` only reads.

## Module map

| Module | Files | Responsibility |
|---|---|---|
| `gateway` | `src/gateway/gateway.{h,cpp}` | Startup, shared state, task creation, watchdog |
| `meter` | `src/meter/meter.{h,cpp}` | Modbus polling, decoding, retries, failure reporting |
| `communication` | `src/communication/modbus_rtu.{h,cpp}`, `mqtt_service.{h,cpp}` | Modbus RTU master and Wi-Fi/MQTT service |
| `display` | `src/display/display.{h,cpp}` | OLED initialization and rendering |
| `include` | `src/include/config.h`, `telemetry.h` | Configuration constants and the `MeterSample` type |
| entry point | `src/main.cpp` | Calls `gateway::begin()` and idles |

`main.cpp` contains no application logic. Everything else is reached from
`gateway::begin()`.

## Task model

| Task | Entry point | Core | Priority | Stack | Job |
|---|---|---|---|---|---|
| `poll` | `meter::pollTask` | 0 | 3 | 4096 B | Poll the meter once per second, decode, enqueue |
| `net` | `communication::netTask` | 1 | 2 | 8192 B | Keep Wi-Fi and MQTT alive, publish samples |
| `ui` | `display::uiTask` | 1 | 1 | 4096 B | Redraw the OLED every 500 ms |

The poll task runs on core 0 so fieldbus timing is not affected by the Wi-Fi
stack on core 1. It is also the task registered with the task watchdog: if it
stops feeding the watchdog, the device reboots instead of hanging silently.

## Data flow

```
meter::pollTask ──xQueueSend──> sample queue ──xQueueReceive──> communication::netTask ──> MQTT
       │
       └──publishLatest──> latest sample (mutex) ──copyLatest──> display::uiTask ──> OLED
```

- The queue carries `MeterSample` values from the poll task to the network
  task. It holds 16 entries. `xQueueSend` uses a zero timeout, so a full queue
  drops the sample instead of blocking the fieldbus.
- The latest sample is protected by a mutex. The display task copies it and
  renders it; the poll task overwrites it after every successful poll.
- Counters (`totalPolls`, `totalErrors`, `consecutiveFailures`,
  `droppedSamples`) are written by one task each and read by the others. They
  are `volatile` 32-bit values, which are atomic on the ESP32.

## Shared state

`gateway::SharedState` is the only global object. It holds:

| Field | Written by | Read by |
|---|---|---|
| `sampleQueue` | gateway (created once) | meter, communication |
| `latestMutex` | gateway (created once) | meter, display |
| `latestSample` | meter (under mutex) | display (under mutex) |
| `consecutiveFailures` | meter | meter, display |
| `totalPolls` | meter | diagnostics |
| `totalErrors` | meter | communication, display |
| `droppedSamples` | meter | communication, display |
| `networkUp` | communication | display |
| `displayReady` | gateway | display |

## Startup sequence

1. Serial at 115200 baud, product line and stable boot identifier.
2. Status LED configured low.
3. NVS boot counter incremented (`NVS boots=<n>`).
4. I2C and SSD1306 initialized (`OLED OK` or `OLED FAIL`).
5. Meter UART opened (9600 8N1, RX 18, TX 17).
6. MQTT client configured (server, port, buffer size).
7. Queue and mutex created.
8. Task watchdog initialized (10 s).
9. The three tasks are created and pinned to their cores.

## Memory footprint

The refactored firmware builds to about 45 KB of static RAM (13.8% of the
ESP32-S3's 320 KB) and about 717 KB of flash (21.5% of the 3.2 MB application
partition). The module split does not add dynamic allocation beyond the queue
and the mutex that the original firmware already created.

## Design rules

- No class is introduced unless it already existed (`ModbusRtuMaster`).
- Modules expose a small `begin()` plus a task entry point; there are no
  virtual interfaces, callbacks or dependency-injection layers.
- Configuration is compile-time and lives in `src/include/config.h`.
- Serial lines that the scenarios assert on are treated as an API.
