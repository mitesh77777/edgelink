# Communication

EdgeLink has two communication paths: Modbus RTU on the field side and MQTT
over Wi-Fi on the cloud side. They are independent: a failure on one does not
stop the other.

## Modbus RTU

### Physical layer

| Setting | Value |
|---|---|
| Interface | UART (RS-485 transceiver on real hardware) |
| Baud rate | 9600 |
| Frame | 8 data bits, no parity, 1 stop bit (8N1) |
| ESP32 RX pin | GPIO 18 (meter TX) |
| ESP32 TX pin | GPIO 17 (meter RX) |
| Slave address | 1 |
| Response timeout | 300 ms |

### Request

The gateway reads eight input registers with function `0x04`:

```
[slave] [0x04] [start hi] [start lo] [qty hi] [qty lo] [crc lo] [crc hi]
   01      04       00         00         00        08       crc    crc
```

### Response

```
[slave] [0x04] [byte count] [data ...] [crc lo] [crc hi]
```

The master validates, in order:

1. At least four bytes arrived.
2. The CRC-16/MODBUS over all bytes except the last two matches.
3. The slave address matches.
4. The function code is either the request function or `function | 0x80`.
5. The byte count matches `qty * 2` and the frame is long enough.

Any failure is reported as `TIMEOUT`, `CRC_ERROR`, `EXCEPTION` or `BAD_REPLY`.

### Register map

| Register | Quantity | Scale | Notes |
|---|---|---|---|
| 0 | Voltage | V x10 | 2300 = 230.0 V |
| 1 | Current | A x10 | 52 = 5.2 A |
| 2-3 | Active power | W | 32-bit, high word first |
| 4 | Frequency | Hz x10 | 500 = 50.0 Hz |
| 5 | Power factor | x100 | 95 = 0.95 |
| 6-7 | Active energy | Wh | 32-bit, high word first |

### Timing

- Poll interval: 1000 ms, scheduled with `vTaskDelayUntil` so the cadence does
  not drift.
- Retries: up to 3 attempts per poll, with a 50 ms back-off between attempts.
- Inter-frame gap: 3.5 character times (about 4.01 ms at 9600 baud). The
  master uses the same rule to decide when a reply frame has ended.

### Failure handling

| Result | Meaning | Gateway behaviour |
|---|---|---|
| `TIMEOUT` | No reply within 300 ms | Retry, then report `METER FAIL reason=TIMEOUT` |
| `CRC_ERROR` | Reply arrived corrupted | Reject the frame, report `METER FAIL reason=CRC_ERROR` |
| `EXCEPTION` | Slave returned an exception code | Report `METER FAIL reason=EXCEPTION code=0x..` |
| `BAD_REPLY` | Wrong address, function or length | Report `METER FAIL reason=BAD_REPLY` |

After a failed poll the status LED turns off and the display shows
`MTR DOWN`. The next successful poll resets the failure streak and turns the
LED back on.

## MQTT

### Connection

| Setting | Value |
|---|---|
| Broker | `broker.hivemq.com` |
| Port | 1883 (plain MQTT, no TLS) |
| Client ID | `gw-<chip id in hex>` |
| Keep-alive | PubSubClient default |
| Buffer | 512 bytes |

The client connects with a last will on the status topic (`offline`, retained)
and publishes `online` (retained) after a successful connect. If the broker
connection drops, the network task logs `MQTT LOST`, retries every 5 seconds
and keeps polling the meter in the meantime.

### Topics

| Topic | Direction | Payload |
|---|---|---|
| `rnalbuga/gateway/meter1/telemetry` | publish | JSON sample |
| `rnalbuga/gateway/meter1/status` | publish | `online` / `offline` (retained) |

The topic names are kept from the upstream project so existing subscribers
continue to work.

### Payload

```json
{
  "seq": 12,
  "voltage": 230.0,
  "current": 5.2,
  "power": 1136,
  "frequency": 50.0,
  "pf": 0.95,
  "energy_wh": 3,
  "errors": 0,
  "dropped": 0
}
```

| Field | Unit | Source |
|---|---|---|
| `seq` | - | Poll counter, starts at 1 |
| `voltage` | V | Register 0 / 10 |
| `current` | A | Register 1 / 10 |
| `power` | W | Registers 2-3 |
| `frequency` | Hz | Register 4 / 10 |
| `pf` | - | Register 5 / 100 |
| `energy_wh` | Wh | Registers 6-7 |
| `errors` | - | Total failed polls since boot |
| `dropped` | - | Samples dropped because the queue was full |

### Diagnostics

The serial console reports the communication state:

```
WIFI CONNECTING
WIFI OK ip=10.13.37.2
MQTT CONNECTING
MQTT OK
PUB rnalbuga/gateway/meter1/telemetry 116 bytes
```

Failure and recovery lines:

```
WIFI FAIL
WIFI LOST
MQTT FAIL rc=-2
MQTT LOST
PUB FAIL rc=-1
QUEUE DROP dropped=1
```

`rc` is the PubSubClient state code, which makes a failed connect or publish
easy to identify.
