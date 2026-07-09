# Sensors

helloesp carries three I2C sensors on a single shared bus, all read from
`src/main.cpp` (there is no separate `sensors.cpp`/`sensors.h` compiled
module today - see `src/sensors.h` for a documented reference of the
relevant functions as they exist in `main.cpp`):

| Sensor       | Library                | Measures                     | I2C address |
|--------------|-------------------------|-------------------------------|-------------|
| Bosch BME280 | `Adafruit_BME280`       | Temperature, humidity, pressure | `0x76` (explicit, `bme.begin(0x76)`) |
| AMS CCS811   | `Adafruit_CCS811`       | eCO2, TVOC                     | `0x5A` (library default, `ccs.begin()`) |
| Maxim DS3231 | `RTClib` (`RTC_DS3231`) | Battery-backed date/time + internal die temp | `0x68` (fixed) |
| SSD1306 OLED | `Adafruit_SSD1306`      | (display, not a sensor)        | `0x3C` |

## I2C bus

- All four devices share one `Wire` bus using the ESP32 Arduino default
  pins (SDA=GPIO21, SCL=GPIO22). `Wire.begin()` is invoked implicitly by
  the first sensor's `begin()` call (`bme.begin(0x76)`).
- `Wire.setTimeOut(100)` is set **before** any sensor `begin()`, bounding
  every I2C transaction to 100ms so a stuck/glitched device can't hang
  the loop indefinitely.
- If BME280 and CCS811 are both degraded at the same time, the firmware
  treats it as a wedged bus rather than two coincident sensor failures:
  it ends `Wire`, manually toggles SCL up to 9 times to release a stuck
  slave, restarts `Wire`, and re-runs both sensors' `begin()`. This is
  rate-limited internally so it can't thrash the bus.

## Public JSON API (`/stats`)

The homepage/console poll `GET /stats` (also pushed automatically every
**15 seconds** over the outbound WebSocket relay as a `stats_update`
event, when connected) for a snapshot that includes, among system-health
fields, the following sensor-derived fields:

| JSON field | Type | Unit | Source |
|---|---|---|---|
| `temperature.celsius` / `temperature.fahrenheit` | number | °C / °F | BME280 ambient temperature |
| `humidity_percent` | number | %RH (0-100) | BME280 relative humidity |
| `pressure_hpa` | number | hPa | BME280 barometric pressure |
| `altitude_ft` | number | feet | Derived from `pressure_hpa` vs. a fixed 1013.25 hPa sea-level reference (`SEALEVELPRESSURE_HPA`); **not** a live pressure re-read |
| `heat_index.celsius` / `heat_index.fahrenheit` | number | °C / °F | NWS/Rothfusz heat index computed from `temperature.fahrenheit` + `humidity_percent` |
| `co2_ppm` | integer | ppm | CCS811 eCO2 |
| `voc_ppb` | integer | ppb | CCS811 TVOC |
| `sensors.bme_ok` | boolean | - | `true` unless BME280 has had no good read in the last 2 minutes |
| `sensors.ccs_ok` | boolean | - | `true` unless CCS811 has had no good read in the last 2 minutes |
| `sensors.oled_ok` | boolean | - | Display init succeeded at boot (not an environmental sensor) |
| `sensors.rtc_ok` | boolean | - | DS3231 init succeeded at boot |
| `cpu_temp.celsius` / `cpu_temp.fahrenheit` | number | °C / °F | **ESP32 internal die temperature**, not an environmental reading - don't confuse with `temperature` (BME280) |
| `timestamp` | string | ISO-8601 with offset | System clock, pre-seeded from the DS3231 at boot and kept authoritative via periodic NTP sync |

This is the exact field list emitted by `buildStatsJson()` in
`src/main.cpp`; the JSON payload shape is not altered by this
documentation change. When a Shelly smart plug is configured, `/stats`
also appends `power_w` / `energy_today_wh` / `energy_total_wh` - those
are power-monitoring fields, not environmental sensor data, and are
omitted entirely (not zeroed) when no Shelly is configured.

### Admin-only sensor diagnostics (not on the public site)

Two additional endpoints exist behind admin auth (LAN + HTTP Basic) and
are **not** part of the public web UI:

- `GET/POST /admin/sensor-health` - per-sensor retirement state:
  `{"bme280":{"retired":bool,"retired_unix":int,"consecutive_bad":int,"degraded_now":bool}, "ccs811":{...}, "retire_threshold":30}`.
  POST with `?clear=bme280` or `?clear=ccs811` un-retires that sensor.
- `GET /admin/selftest` - human-readable pass/warn/fail diagnostics for
  BME280, CCS811, OLED, DS3231, Shelly, NTP, and free heap, including
  live RTC date/time + internal die temperature read directly from the
  handler.

## Polling cadence

There is no single fixed "sensor task" timer; reads happen from a mix of
on-demand and periodic call sites:

- **CCS811 (eCO2/TVOC):** polled once per `loop()` iteration, gated by
  `ccs.available()` (the CCS811's own internal ~1s measurement cycle
  under its default drive mode). This is the *only* place CCS811 is ever
  read live - HTTP route handlers only read the cached `cached_co2` /
  `cached_voc` globals, never call `ccs.readData()` themselves.
- **BME280 (temp/humidity/pressure):** read live on every call to
  `safeBmeTemp()` / `safeBmeHumidity()` / `safeBmePressureHpa()`
  (via `readSensors()`), which happens:
  - once at boot (if `bme.begin(0x76)` succeeds),
  - every 15s from the WebSocket `stats_update` push (main loop),
  - on every direct `GET /stats` request (AsyncTCP task), and
  - every 5 minutes, at each wall-clock 5-minute boundary, from
    `logStats()` (CSV history write, main loop).

  Unlike CCS811, BME280 getters perform a live I2C transaction **even
  when called from an HTTP route handler**, concurrently with whatever
  the main loop is doing on the same bus. The Arduino-ESP32 `Wire`
  driver serializes access across tasks, so this doesn't corrupt reads,
  but it does mean a `/stats` request can briefly block on the bus if
  the main loop is mid-transaction, and vice versa.
- **DS3231 RTC:** live reads (`rtc.now()` / `rtc.getTemperature()`) happen
  inline wherever needed rather than through a dedicated wrapper, and are
  infrequent: once at boot, to pre-seed the system clock, and on-demand
  from the `/admin/selftest` handler (AsyncTCP task) when an admin loads
  that diagnostic. The OLED's clock page and the `timestamp` field in
  `/stats` both read the ESP32 **system clock** (`getLocalTime()`), not
  the RTC directly. The RTC is *written* (`rtc.adjust()`) once NTP syncs
  successfully - both right after boot and, if NTP was slow to arrive,
  from a once-per-minute late-sync recovery check in the main loop -
  which is how the battery-backed time stays authoritative across
  reboots without needing frequent live RTC reads.
- **Sensor health persistence:** `evalSensorHealth()` runs once per
  5-minute `logStats()` cycle and writes `/sensor_health.json` only when
  a retirement transition occurs.

## Known caveats

- **CCS811 burn-in:** the CCS811 needs a warm-up period before eCO2/TVOC
  readings stabilize - the firmware's own self-test labels a stale
  CCS811 reading as "sensor stale; CCS811 warms up over first 20
  minutes". Readings taken in the first ~20 minutes after power-up (and
  especially after a very first power-up, before the sensor has ever
  been burned in) should be treated as unreliable; AMS's datasheet
  recommends a longer burn-in (hours) for full accuracy.
- **BME280 vs. BMP280 address conflict:** both the Adafruit BME280 and
  Bosch BMP280 default to I2C address `0x77`, with `0x76` selectable via
  the SDO pin. This firmware explicitly requests `0x76`
  (`bme.begin(0x76)`), so the sensor's SDO pin must be pulled low; if a
  BMP280 (no humidity channel) is substituted, or SDO floats/goes high,
  `bme.begin(0x76)` will fail to find a BME280 there and the firmware
  falls back to serving stale/seed values with `sensors.bme_ok:false`.
- **Sanity-range rejection, not error propagation:** out-of-datasheet or
  NaN reads (BME280: -40..85°C, 0..100 %RH, 300..1100 hPa; CCS811:
  eCO2/TVOC > 32768, since `0xFFFF` indicates a bus-read error) are
  silently rejected in favor of the last-known-good cached value. A
  `/stats` client cannot distinguish "sensor currently glitching but
  showing a slightly stale value" from "sensor reading fine" except via
  the `sensors.bme_ok` / `sensors.ccs_ok` flags, which only flip to
  `false` after **2 minutes** of no good read (`SENSOR_STALE_MS`).
- **Retirement is a separate, longer-lived signal:** after roughly
  **2.5 hours** (30 consecutive 5-minute logStats cycles) of sustained
  degradation, a sensor is marked "retired" in `/sensor_health.json` and
  the firmware stops attempting to interpret its output as live data
  until an admin clears the flag via `POST /admin/sensor-health`.
- **Altitude is not barometrically calibrated:** `altitude_ft` assumes a
  fixed standard-atmosphere sea-level pressure of 1013.25 hPa
  (`SEALEVELPRESSURE_HPA`), not the actual local sea-level pressure, so
  it will drift with weather and should be treated as a rough estimate.
- **`cpu_temp` is not an environmental reading:** it's the ESP32's
  internal die/junction temperature sensor (`temperatureRead()`), which
  reads noticeably above ambient - don't conflate it with the BME280
  `temperature` field.
