# Simulation

The whole system runs in Wokwi: the ESP32-S3 firmware, the OLED and a custom
energy-meter chip that speaks real Modbus RTU. No hardware is required.

## Project files

| File | Purpose |
|---|---|
| `diagram.json` | Circuit: ESP32-S3, custom meter chip, SSD1306, LED and resistor |
| `wokwi.toml` | Points Wokwi at the firmware binaries and the custom chip WASM |
| `chips/energy-meter.chip.c` | Custom meter chip (C, compiled to WASM) |
| `chips/energy-meter.chip.json` | Chip name, pins and control definitions |
| `test/*.scenario.yaml` | Headless automation scenarios |

## Circuit

| Connection | ESP32-S3 pin | Notes |
|---|---|---|
| Meter VCC / GND | 3V3 / GND | Meter is powered from the board |
| Meter RX | GPIO 17 | ESP32 transmits to the meter |
| Meter TX | GPIO 18 | ESP32 receives from the meter |
| OLED VCC / GND | 3V3 / GND | |
| OLED SDA | GPIO 8 | I2C data |
| OLED SCL | GPIO 9 | I2C clock |
| Status LED | GPIO 2 | Through a 220 ohm resistor to GND |

The meter and the OLED sit on the left of the board, the status LED on the
right. Wire colours follow the usual convention: red for power, black for
ground, green/blue for the meter UART, purple/orange for I2C and yellow for
the LED.

## Custom meter chip

The chip is a Modbus RTU slave at address 1. It implements:

- Function `0x03` (read holding registers) and `0x04` (read input registers).
- CRC-16/MODBUS on requests and replies.
- t3.5 inter-frame framing: every received byte restarts a 4.01 ms timer, and
  the frame is processed when the line goes quiet.
- A 5 ms response turnaround delay, like a real meter.
- Exception responses for illegal functions, values and addresses.
- Live energy integration: the energy register grows every second according to
  the present voltage and current.

### Controls

| Control | Range | Meaning |
|---|---|---|
| `voltage` | 180-260 | Line voltage in volts |
| `current` | 0-600 | Load current in 0.1 A steps |
| `faultMode` | 0-2 | 0 = healthy, 1 = silent, 2 = corrupted CRC |

Power is computed by the chip as `voltage x current x 0.95`, so the decoded
value can be checked by hand. For example, 230 V and 5.2 A give 1136 W.

### Fault modes

| Mode | Behaviour | What it exercises |
|---|---|---|
| 0 | Normal replies | Decode path |
| 1 | No reply at all | Master timeout, retries, recovery |
| 2 | Reply with a deliberately wrong CRC | CRC rejection, no bad publish |

## Scenarios

| Scenario | What it proves |
|---|---|
| `test/meter-poll.scenario.yaml` | A full Modbus round trip decodes exactly: 230.0 V x 5.2 A x 0.95 = 1136 W, and polling continues |
| `test/fault-injection.scenario.yaml` | Timeout, CRC rejection and automatic recovery, then a load change to 30.0 A / 6555 W |
| `test/mqtt-publish.scenario.yaml` | Wi-Fi associates, the broker connects and telemetry is published |

## Running the simulation

```bash
# 1. Compile the custom chip (the WASI toolchain is fetched automatically)
wokwi-cli chip compile chips/energy-meter.chip.c -o chips/energy-meter.chip.wasm

# 2. Build the firmware
pio run

# 3. Run a scenario (needs WOKWI_CLI_TOKEN from https://wokwi.com/dashboard/ci)
export WOKWI_CLI_TOKEN=...
wokwi-cli . --scenario test/meter-poll.scenario.yaml
wokwi-cli . --scenario test/fault-injection.scenario.yaml
wokwi-cli . --scenario test/mqtt-publish.scenario.yaml
```

The token is read from the environment and is never stored in the repository.

For interactive use, open the folder in VS Code with the Wokwi extension and
run **Wokwi: Start Simulator**.

## Screenshots

The OLED screenshots in `docs/images/` were captured headlessly:

```bash
wokwi-cli . --screenshot-part oled --screenshot-time 10000 \
  --screenshot-file docs/images/oled-normal.png --timeout 12000
```

| Image | State |
|---|---|
| `oled-normal.png` | 230.0 V, 5.2 A, 1136 W, links up |
| `oled-heavy-load.png` | 260.0 V, 60.0 A, 14820 W |
| `oled-meter-down.png` | Meter silent, `MTR DOWN`, error count rising |

## CI

`.github/workflows/ci.yml` compiles the chip, builds the firmware and runs the
three scenarios on GitHub Actions. It needs a `WOKWI_CLI_TOKEN` repository
secret. The workflow retries only the known Wokwi websocket transport error
(close code 1006); a failed assertion still fails on the first attempt.

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| `WIFI FAIL` in the simulator | The Wokwi gateway only listens on channel 6; the firmware uses it |
| `MQTT FAIL rc=-2` | Broker unreachable or DNS not ready; the task retries every 5 s |
| `METER FAIL reason=TIMEOUT` at boot | The chip WASM is missing or stale; recompile it |
| `OLED FAIL` | I2C wiring or address changed in `diagram.json` |
| Scenario times out | The firmware was not rebuilt after a source change |
