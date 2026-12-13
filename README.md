# EdgeLink — Industrial IoT Communication Gateway

EdgeLink is an ESP32-S3 firmware that reads an industrial energy meter over
Modbus RTU (RS-485) and publishes the measurements to an MQTT broker, while
showing live values on a local OLED. It is built from small, single-purpose
modules on top of FreeRTOS and is simulated end to end in Wokwi, including a
custom meter chip that can be driven into failure on demand.

A small industrial site usually has an energy meter with an RS-485 Modbus port
and a network connection, but no simple way to move the readings into a
monitoring system. EdgeLink sits between the two:

- It is the only Modbus master on the bus, so polling stays deterministic.
- It keeps the local display alive when the network is down.
- It publishes one JSON document per sample to an MQTT topic that a dashboard
  or historian can subscribe to.

## Features

- Hand-written Modbus RTU master: function `0x04`, CRC-16/MODBUS, t3.5 frame
  delimiting, response timeout, exception decoding and bounded retries.
- Three FreeRTOS tasks: meter polling on core 0, network and display on core 1.
- Queue-based telemetry pipeline: a stalled broker drops samples instead of
  blocking the fieldbus; dropped samples are counted and reported.
- MQTT publishing with a JSON payload and a retained `online`/`offline` status
  topic (last will).
- OLED layout with EdgeLink branding, live measurements and link status.
- Custom Wokwi energy-meter chip with live energy integration and fault
  injection (silent, bad CRC).
- Three headless simulation scenarios covering polling, fault recovery and
  MQTT publishing.

## Architecture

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

## Repository structure

```
.
├── chips/                  # Wokwi custom energy-meter chip
├── docs/images/            # OLED screenshots
├── src/
│   ├── communication/      # Modbus RTU master, Wi-Fi/MQTT service
│   ├── display/            # SSD1306 rendering
│   ├── gateway/            # startup, shared state, task layout
│   ├── include/            # configuration and telemetry types
│   ├── meter/              # polling, decoding, retries
│   └── main.cpp            # entry point
├── test/                   # headless Wokwi scenarios
├── diagram.json            # Wokwi circuit
├── platformio.ini          # build configuration
├── wokwi.toml              # simulator configuration
└── NOTICE                  # provenance and licensing
```

## Build and simulate

### Prerequisites

- [PlatformIO Core](https://platformio.org/install/cli)
- [Wokwi CLI](https://docs.wokwi.com/wokwi-ci/cli-installation) and a Wokwi
  CLI token from <https://wokwi.com/dashboard/ci>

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

## Screenshots

![EdgeLink OLED showing live measurements](docs/images/oled-normal.png)

*Normal operation: 230.0 V, 5.2 A, 1136 W, 50.0 Hz, PF 0.95, energy
integrating, meter and broker links up.*

![EdgeLink OLED under heavy load](docs/images/oled-heavy-load.png)

*Heavy load: 260 V and 60.0 A, decoded as 14820 W (260.0 × 60.0 × 0.95).*

![EdgeLink OLED with the meter down](docs/images/oled-meter-down.png)

*Meter silent: the header dot is hollow, the last good reading stays on screen,
and the status line reports `MTR DOWN` with the error count.*

The images were captured headlessly from the simulator with
`wokwi-cli --screenshot-part oled`.

## MQTT payload and register map

```json
{"seq":12,"voltage":230.0,"current":5.2,"power":1136,"frequency":50.0,"pf":0.95,"energy_wh":3,"errors":0,"dropped":0}
```

| Register | Quantity | Scale |
|---|---|---|
| 0 | Voltage | V ×10 |
| 1 | Current | A ×10 |
| 2–3 | Active power | W (32-bit, high word first) |
| 4 | Frequency | Hz ×10 |
| 5 | Power factor | ×100 |
| 6–7 | Active energy | Wh (32-bit, high word first) |

## Error handling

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

Recovery is automatic: when the meter answers again the next poll succeeds, the
failure streak resets, and publishing resumes.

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

`BOOT modbus-mqtt-gateway` is kept unchanged as a stable serial identifier for
the automated scenarios; the product name is reported on the line above it and
on the OLED.

## Verification

| Check | Result |
|---|---|
| `pio run` | SUCCESS — RAM 13.8% (45,080 B), flash 21.5% (717,041 B) |
| `wokwi-cli chip compile` | SUCCESS — 67.2 KB WASM |
| `wokwi-cli lint` | 1 info: the ESP32-S3 board type is undocumented (pre-existing) |
| `meter-poll` scenario | passed |
| `fault-injection` scenario | passed |
| `mqtt-publish` scenario | passed |

## Design notes

- **Poll task on core 0.** Keeps fieldbus timing away from the Wi-Fi stack on
  core 1.
- **Queue instead of a shared buffer for telemetry.** The poll task never
  blocks on the network; a full queue drops the newest sample.
- **Fixed-point values.** The meter's scaling is kept in the sample struct;
  floating point is only used when formatting.
- **Hand-written Modbus master.** The framing and error handling stay visible
  and testable, and no extra dependency is needed.

Limitations: one meter and one fixed register block; plain MQTT without TLS; no
persistent telemetry storage; compile-time configuration only.

## Upstream attribution

EdgeLink is based on the Modbus RTU → MQTT gateway published by Rohit R.
Nalbuga (GitHub: [ADuetrohit](https://github.com/ADuetrohit)):

<https://github.com/ADuetrohit/modbus-mqtt-gateway>

The upstream project provided the initial firmware, the hand-written Modbus RTU
master, the custom Wokwi energy-meter chip and the simulation scenarios. The
upstream repository does not declare a license; see [NOTICE](NOTICE) for
provenance and third-party licensing.

Changes in this repository:

- Split `main.cpp` into `gateway/`, `meter/`, `communication/`, `display/` and
  `include/` modules; `main.cpp` is now only the entry point.
- Centralized configuration constants in `src/include/config.h`.
- Added a dropped-sample counter and improved link diagnostics.
- Redesigned the OLED layout with EdgeLink branding, measurements and link
  status.
- Rearranged the Wokwi circuit for a cleaner layout.
- Rewrote the README.
