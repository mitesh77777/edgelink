# EdgeLink — Industrial IoT Communication Gateway

An ESP32-based embedded communication gateway that collects electrical
measurements from an industrial energy meter using Modbus RTU and publishes
them to an MQTT broker using FreeRTOS.

EdgeLink polls a Modbus RTU energy meter over RS-485, decodes voltage,
current, power, frequency, power factor and energy, shows the readings on a
local OLED, and publishes the same sample as JSON to an MQTT broker. The
firmware is split into small modules and is simulated end to end in Wokwi,
including a custom meter chip that can be driven into failure on demand.

## Overview and practical use case

A small industrial site usually has an energy meter with an RS-485 Modbus port
and a network connection, but no simple way to move the readings into a
monitoring system. EdgeLink sits between the two:

- It is the only Modbus master on the bus, so polling stays deterministic.
- It keeps the local display alive when the network is down.
- It publishes one JSON document per sample to an MQTT topic that a dashboard
  or historian can subscribe to.

The same firmware runs in the Wokwi simulator, where the meter is a custom
chip written in C. That makes the failure paths — a silent slave, a corrupted
frame — reproducible in CI instead of only on a bench.

## Core features

- Hand-written Modbus RTU master: function `0x04`, CRC-16/MODBUS, t3.5 frame
  delimiting, response timeout, exception decoding and bounded retries.
- Three FreeRTOS tasks: meter polling on core 0, network and display on core 1.
- Queue-based telemetry pipeline: a stalled broker drops samples instead of
  blocking the fieldbus. Dropped samples are counted and reported.
- MQTT publishing with a JSON payload and a retained `online`/`offline` status
  topic (last will).
- OLED layout with EdgeLink branding, live measurements and link status.
- Custom Wokwi energy-meter chip with live energy integration and fault
  injection (silent, bad CRC).
- Three headless simulation scenarios that also run in CI.

## System architecture

```mermaid
flowchart LR
  subgraph ESP32["ESP32-S3 · Arduino + FreeRTOS"]
    P["meter::pollTask<br/>core 0 · priority 3"]
    N["communication::netTask<br/>core 1 · priority 2"]
    U["display::uiTask<br/>core 1 · priority 1"]
    Q[("sample queue<br/>16 × MeterSample")]
    S[("latest sample<br/>+ mutex")]
    P -->|"xQueueSend (non-blocking)"| Q
    P -->|"publishLatest"| S
    Q -->|"xQueueReceive"| N
    S -->|"copyLatest"| U
  end
  M["Energy meter<br/>Modbus RTU slave · addr 1"] -->|"RS-485 · 9600 8N1"| P
  N -->|"MQTT/TCP"| B[("MQTT broker")]
  U -->|"I2C"| O["SSD1306 OLED"]
```

The poll task is the only writer to the fieldbus. It never waits for the
network: samples go into a queue, and the network task publishes them when it
can. The display task reads the latest sample through a mutex, so it keeps
showing the last good reading while the meter is down.

More detail: [docs/architecture.md](docs/architecture.md).

## Technology stack

| Layer | Technology |
|---|---|
| MCU | ESP32-S3 (Arduino framework, ESP-IDF underneath) |
| Build | PlatformIO, espressif32 6.5.0 (Arduino core 2.0.x) |
| RTOS | FreeRTOS (tasks, queue, mutex, task watchdog) |
| Fieldbus | Hand-written Modbus RTU master over UART |
| Messaging | PubSubClient (MQTT 3.1.1) over Wi-Fi |
| Display | Adafruit SSD1306 + Adafruit GFX |
| Simulation | Wokwi, custom chip in C compiled to WASM |
| CI | GitHub Actions |

## Repository structure

```
.
├── .github/workflows/ci.yml
├── .gitattributes
├── chips/
│   ├── energy-meter.chip.c
│   └── energy-meter.chip.json
├── docs/
│   ├── architecture.md
│   ├── communication.md
│   ├── simulation.md
│   └── images/
│       ├── oled-normal.png
│       ├── oled-heavy-load.png
│       └── oled-meter-down.png
├── src/
│   ├── main.cpp
│   ├── communication/
│   │   ├── modbus_rtu.cpp
│   │   ├── modbus_rtu.h
│   │   ├── mqtt_service.cpp
│   │   └── mqtt_service.h
│   ├── display/
│   │   ├── display.cpp
│   │   └── display.h
│   ├── gateway/
│   │   ├── gateway.cpp
│   │   └── gateway.h
│   ├── include/
│   │   ├── config.h
│   │   └── telemetry.h
│   └── meter/
│       ├── meter.cpp
│       └── meter.h
├── test/
│   ├── fault-injection.scenario.yaml
│   ├── meter-poll.scenario.yaml
│   └── mqtt-publish.scenario.yaml
├── diagram.json
├── NOTICE
├── platformio.ini
├── README.md
└── wokwi.toml
```

## End-to-end communication workflow

1. **Boot** — `gateway::begin()` starts serial, increments the NVS boot
   counter, initializes the OLED and the meter UART, creates the queue and
   mutex, and starts the three tasks.
2. **Poll** — every second the poll task sends a function `0x04` request for
   eight input registers. It validates the reply (CRC, address, function,
   byte count) and decodes the fixed-point values.
3. **Hand-off** — the decoded sample is stored as the latest sample and pushed
   to the queue. If the queue is full, the sample is dropped and counted.
4. **Publish** — the network task keeps Wi-Fi and MQTT connected, receives a
   sample and publishes a JSON document to the telemetry topic.
5. **Display** — the display task copies the latest sample and redraws the
   OLED every 500 ms.

### MQTT payload

```json
{"seq":12,"voltage":230.0,"current":5.2,"power":1136,"frequency":50.0,"pf":0.95,"energy_wh":3,"errors":0,"dropped":0}
```

### Register map (function `0x04`)

| Register | Quantity | Scale |
|---|---|---|
| 0 | Voltage | V ×10 |
| 1 | Current | A ×10 |
| 2–3 | Active power | W (32-bit, high word first) |
| 4 | Frequency | Hz ×10 |
| 5 | Power factor | ×100 |
| 6–7 | Active energy | Wh (32-bit, high word first) |

More detail: [docs/communication.md](docs/communication.md).

## Build and simulation

### Prerequisites

- [PlatformIO Core](https://platformio.org/install/cli)
- [Wokwi CLI](https://docs.wokwi.com/wokwi-ci/cli-installation) and a CI token
  from <https://wokwi.com/dashboard/ci>

### Build the firmware

```bash
pio run
```

### Compile the custom chip

```bash
wokwi-cli chip compile chips/energy-meter.chip.c -o chips/energy-meter.chip.wasm
```

### Run the scenarios

```bash
export WOKWI_CLI_TOKEN=...   # keep the token out of the repository

wokwi-cli . --scenario test/meter-poll.scenario.yaml
wokwi-cli . --scenario test/fault-injection.scenario.yaml
wokwi-cli . --scenario test/mqtt-publish.scenario.yaml
```

### Interactive simulation

Open the folder in VS Code with the Wokwi extension and run
**Wokwi: Start Simulator**.

More detail: [docs/simulation.md](docs/simulation.md).

## Demonstration

![EdgeLink OLED showing live measurements](docs/images/oled-normal.png)

*Normal operation: 230.0 V, 5.2 A, 1136 W, 50.0 Hz, PF 0.95, energy
integrating, meter and broker links up.*

![EdgeLink OLED under heavy load](docs/images/oled-heavy-load.png)

*Heavy load: the meter controls are set to 260 V and 60.0 A. The decoded power
is 14820 W, which is 260.0 × 60.0 × 0.95.*

![EdgeLink OLED with the meter down](docs/images/oled-meter-down.png)

*Meter silent: the header dot is hollow, the last good reading stays on
screen, and the status line reports `MTR DOWN` with the error count.*

All three images were captured headlessly from the simulator with
`wokwi-cli --screenshot-part oled`. The Wokwi CLI can only capture parts that
have a framebuffer, so the demonstration images are OLED captures; the circuit
layout is described in [docs/simulation.md](docs/simulation.md).

## Error handling and recovery

| Failure | Detection | Behaviour |
|---|---|---|
| Slave does not answer | 300 ms response timeout | Retry up to 3 times, then `METER FAIL reason=TIMEOUT`; status LED off; display shows `MTR DOWN` |
| Corrupted reply | CRC-16 mismatch | Frame rejected, `METER FAIL reason=CRC_ERROR`; no bad data is published |
| Modbus exception | Function code with the `0x80` bit set | Exception code logged, `METER FAIL reason=EXCEPTION code=0x..` |
| Wrong address, function or length | Reply validation | `METER FAIL reason=BAD_REPLY` |
| Broker unreachable | `mqtt.connect()` fails | `MQTT FAIL rc=..`, retried every 5 s; polling continues |
| Wi-Fi lost | `WiFi.status()` | `WIFI LOST`, reconnect attempt; polling continues |
| Queue full | `xQueueSend` returns false | Sample dropped, `QUEUE DROP` logged, counter in the payload and on the OLED |
| Task stalls | Task watchdog (10 s) | Panic and reboot instead of hanging |

Recovery is automatic: when the meter answers again the next poll succeeds,
the failure streak resets, and publishing resumes. No reboot or manual
intervention is needed.

## Engineering decisions and limitations

Decisions:

- **Poll task on core 0.** Keeps fieldbus timing away from the Wi-Fi stack on
  core 1.
- **Queue instead of a shared buffer for telemetry.** The poll task never
  blocks on the network; a full queue drops the newest sample.
- **Fixed-point values.** The meter's scaling is kept in the sample struct;
  floating point is only used when formatting.
- **Hand-written Modbus master.** The framing and error handling stay visible
  and testable, and no extra dependency is needed.
- **Stable serial contract.** The scenario assertions depend on the serial
  lines, so they are treated as an API.

Limitations:

- One meter, one slave address, one fixed register block.
- No TLS; the broker connection is plain MQTT on port 1883.
- No persistent telemetry storage; samples are lost while the broker is down.
- Configuration is compile-time; there is no runtime provisioning.
- The Wokwi Wi-Fi gateway only listens on channel 6.
- The OLED is the only local UI; there are no buttons.

## Upstream attribution and implemented modifications

EdgeLink is based on the Modbus RTU → MQTT gateway published by Rohit R.
Nalbuga (GitHub: [ADuetrohit](https://github.com/ADuetrohit)):

<https://github.com/ADuetrohit/modbus-mqtt-gateway>

The upstream project provided the initial firmware, the hand-written Modbus
RTU master, the custom Wokwi energy-meter chip, the simulation scenarios and
the CI workflow. The upstream repository does not declare a license; see
[NOTICE](NOTICE) for provenance and third-party licensing.

Changes in this repository:

- Split `main.cpp` into `gateway/`, `meter/`, `communication/`, `display/` and
  `include/` modules; `main.cpp` is now only the entry point.
- Centralized configuration constants in `src/include/config.h`.
- Added a dropped-sample counter and improved link diagnostics.
- Redesigned the OLED layout with EdgeLink branding, measurements and link
  status.
- Rearranged the Wokwi circuit for a cleaner layout.
- Rewrote the README and added `docs/architecture.md`,
  `docs/communication.md` and `docs/simulation.md`.

## Serial contract

The scenarios assert on these lines, so they are treated as an API:

```
BOOT modbus-mqtt-gateway
OLED OK
METER OK seq=<n> V=<v> I=<i> P=<w> E=<wh> retries=<n>
METER FAIL reason=<TIMEOUT|CRC_ERROR|EXCEPTION|BAD_REPLY> streak=<n>
WIFI OK ip=<addr>
MQTT OK
PUB <topic> <n> bytes
```

The `BOOT modbus-mqtt-gateway` line is kept unchanged as a stable serial
identifier for the automated scenarios; the product name is reported on the
line above it and on the OLED.

Diagnostic lines that are not asserted on:

```
EdgeLink gateway starting
NVS boots=<n>
WIFI CONNECTING / WIFI FAIL / WIFI LOST
MQTT CONNECTING / MQTT FAIL rc=<n> / MQTT LOST
PUB FAIL rc=<n>
QUEUE DROP dropped=<n>
```

## Verification

| Check | Result |
|---|---|
| `pio run` | SUCCESS — RAM 13.8% (45,080 B), flash 21.5% (717,041 B) |
| `wokwi-cli chip compile` | SUCCESS — 67.2 KB WASM |
| `wokwi-cli lint` | 1 info: the ESP32-S3 board type is undocumented (pre-existing) |
| `meter-poll` scenario | passed |
| `fault-injection` scenario | passed |
| `mqtt-publish` scenario | passed |

## CI

`.github/workflows/ci.yml` compiles the custom chip, builds the firmware and
runs the three scenarios headless on GitHub Actions. It needs a
`WOKWI_CLI_TOKEN` repository secret. The workflow retries only the known Wokwi
websocket transport error (close code 1006); a failed assertion still fails on
the first attempt.
