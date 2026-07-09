// Copyright (c) 2022-2026 Kristian Kramer (Tech1k)
// Distributed under the MIT software license

#ifndef HELLOESP_SENSORS_H
#define HELLOESP_SENSORS_H

/**
 * @file sensors.h
 * @brief Documented interface for helloesp's onboard environmental sensor
 *        module: Bosch BME280 (temperature/humidity/pressure), AMS CCS811
 *        (eCO2/TVOC), and Maxim/Analog DS3231 (battery-backed RTC).
 *
 * @note Build-layout note: helloesp is currently built as a single Arduino
 * translation unit (`src/main.cpp`; see `check_src_filters = +<src/>` in
 * `platformio.ini`). The declarations below document the exact functions,
 * structs, and call-sites that already exist in `src/main.cpp` today, using
 * their real signatures. This header is NOT `#include`d anywhere and is not
 * compiled as a separate module - it is a documentation-only reference for
 * the sensor API implemented in `main.cpp`, so it can be read on its own
 * without cross-referencing thousands of unrelated lines. If/when the
 * sensor code is split into a real `sensors.cpp`, these prototypes (and
 * their comments) are what that split should preserve.
 *
 * Hardware overview:
 *   - Shared I2C bus (Arduino `Wire`, default ESP32 pins: SDA=GPIO21,
 *     SCL=GPIO22), timeout bounded to 100ms via `Wire.setTimeOut(100)`
 *     before any sensor `begin()` is called.
 *   - BME280 at I2C address 0x76 (explicit; see `bme.begin(0x76)`).
 *   - CCS811 at its library default I2C address (0x5A; see `ccs.begin()`
 *     with no address argument).
 *   - DS3231 RTC at its fixed I2C address (0x68; not configurable).
 *   - SSD1306 OLED also shares the bus at 0x3C (not an environmental
 *     sensor, but relevant to bus contention/recovery below).
 *
 * See docs/SENSORS.md for the full field/unit reference of the public
 * JSON sensor API, polling cadence, and operational caveats (CCS811
 * burn-in, BME280/BMP280 address conflicts, etc.).
 */

#include <stdint.h>

/**
 * @brief Per-sensor persisted health/retirement state.
 *
 * Tracked independently for BME280 and CCS811 (`bmeHealth` / `ccsHealth`
 * globals in main.cpp). Persisted to `/sensor_health.json` on the SD card
 * (see loadSensorHealth() / saveSensorHealth()) so a "retired" sensor
 * survives reboots and doesn't re-trigger a chronicle event on every
 * restart.
 */
struct SensorHealth {
    /** Consecutive logStats() cycles (5 min each) this sensor reported a
     *  degraded read. Reset to 0 on any healthy cycle; not persisted. */
    uint32_t consecutive_bad;
    /** True once consecutive_bad has crossed SENSOR_RETIRE_THRESHOLD
     *  (30 cycles, ~2.5 hours). While retired, safeBme*() getters return
     *  the last cached value without attempting a live I2C read. */
    bool     retired;
    /** Unix timestamp of the retirement transition, or 0 if never retired.
     *  Used to de-duplicate the "sensor retired" chronicle event. */
    uint32_t retired_unix;
};

/**
 * @brief One snapshot of every derived/aggregated sensor + system value
 *        exposed via the JSON API (see docs/SENSORS.md).
 *
 * Populated by readSensors(). eCO2/TVOC are intentionally NOT included
 * here - they are read directly from the `cached_co2` / `cached_voc`
 * globals by callers, since (unlike BME280) the CCS811 is never polled
 * live outside the main loop (see ccsDegraded() and readSensors() notes).
 */
struct SensorData {
    float temp_c, temp_f;       ///< BME280 ambient temperature, °C and °F.
    float humidity;              ///< BME280 relative humidity, %RH (0-100).
    float pressure_hpa;          ///< BME280 barometric pressure, hPa.
    float altitude_ft;           ///< Derived altitude estimate, feet (see safeBmeAltitudeFt()).
    float heat_index_f, heat_index_c; ///< NWS heat index derived from temp_f + humidity, °F and °C.
    float cpu_temp_c, cpu_temp_f; ///< ESP32 internal die temperature (not an environmental reading), °C and °F.
    float mem_percent;           ///< Heap used, percent of total heap (system health, not a sensor).
    float sd_free_mb;            ///< SD card free space, MB (system health, not a sensor).
    float sd_used_mb;            ///< SD card used space, MB (system health, not a sensor).
    int   rssi;                  ///< WiFi RSSI, dBm (system health, not a sensor).
};

/**
 * @brief Read BME280 ambient temperature, validate it, and update the cache.
 *
 * Performs a live, blocking I2C transaction via `bme.readTemperature()`
 * every call (this is not a pure cache read). Safe to call from either
 * the main sensor task loop (`loop()`, via readSensors()/logStats()) or
 * from an ESPAsyncWebServer route handler running on the AsyncTCP task
 * (e.g. the `/stats` handler, via readSensors()) - the ESP32 Arduino
 * `Wire` driver serializes bus access across tasks internally, but a
 * concurrent call from the other context can still block briefly on the
 * bus mutex, so avoid calling this from an ISR or any latency-critical
 * path.
 *
 * @return Last-known-good ambient temperature in degrees Celsius. If
 *         `bmeHealth.retired` is true, or the live read is NaN or falls
 *         outside the BME280 datasheet range (-40..85 °C), the previous
 *         cached value (`cached_temp_c`) is returned unchanged instead of
 *         propagating a bad/glitched reading.
 * @pre I2C bus already initialized and `bme.begin(0x76)` must have
 *      succeeded at boot for live reads to be meaningful; if BME280 init
 *      failed, this returns the seed value (20.0°C) or last good cache.
 */
static float safeBmeTemp();

/**
 * @brief Read BME280 relative humidity, validate it, and update the cache.
 *
 * Same threading/blocking-I2C characteristics as safeBmeTemp(): performs
 * a live `bme.readHumidity()` transaction on every call and is safe to
 * call from both `loop()` and route-handler (AsyncTCP task) context.
 *
 * @return Last-known-good relative humidity in percent (0-100 %RH).
 *         Out-of-range or NaN reads are rejected and the previous cached
 *         value (`cached_humidity`) is returned instead.
 * @pre I2C bus already initialized; BME280 should have `begin()`'d
 *      successfully for the value to reflect live conditions.
 */
static float safeBmeHumidity();

/**
 * @brief Read BME280 barometric pressure, validate it, and update the cache.
 *
 * Same threading/blocking-I2C characteristics as safeBmeTemp(). Also
 * feeds safeBmeAltitudeFt(), which derives altitude from this cached
 * pressure rather than re-reading the sensor.
 *
 * @return Last-known-good barometric pressure in hectopascals (hPa).
 *         Out-of-range (300-1100 hPa) or NaN reads are rejected and the
 *         previous cached value (`cached_pressure_hpa`) is returned
 *         instead.
 * @pre I2C bus already initialized; BME280 should have `begin()`'d
 *      successfully for the value to reflect live conditions.
 */
static float safeBmePressureHpa();

/**
 * @brief Derive estimated altitude from the already-validated pressure
 *        cache (does NOT perform its own I2C read).
 *
 * Unlike the other safeBme*() getters, this is a pure computation over
 * `cached_pressure_hpa` using the standard barometric formula against a
 * fixed sea-level reference of 1013.25 hPa (`SEALEVELPRESSURE_HPA`) - it
 * intentionally avoids calling `bme.readAltitude()` (which would do its
 * own separate raw pressure read and could glitch independently). Safe
 * to call from any context; performs no I2C access.
 *
 * @return Estimated altitude in feet. If the cached pressure is outside
 *         the BME280 datasheet range, or the computed value is NaN or
 *         outside a -1500..30000 ft sanity band, the previous cached
 *         value (`cached_altitude_ft`) is returned instead.
 */
static float safeBmeAltitudeFt();

/**
 * @brief Report whether the BME280 is currently considered degraded.
 *
 * A sensor is "degraded" once more than `SENSOR_STALE_MS` (120000 ms /
 * 2 minutes) have elapsed since its last good read, or - if it has never
 * produced a good read - once `SENSOR_BOOT_GRACE_MS` (60000 ms / 1
 * minute) has elapsed since boot. Pure computation over
 * `lastBmeGoodAt`/`millis()`; performs no I2C access and is safe to call
 * from any context.
 *
 * @return true if the BME280 has not produced a valid reading recently
 *         (or ever, past the boot grace window); false otherwise.
 */
static bool bmeDegraded();

/**
 * @brief Report whether the CCS811 is currently considered degraded.
 *
 * Same staleness/grace-window semantics as bmeDegraded(), evaluated
 * against `lastCcsGoodAt`. Pure computation; safe to call from any
 * context, performs no I2C access.
 *
 * @return true if the CCS811 has not produced a valid eCO2/TVOC reading
 *         recently (or ever, past the boot grace window); false
 *         otherwise.
 */
static bool ccsDegraded();

/**
 * @brief Build one aggregated snapshot of all derived sensor + system
 *        values used by the public JSON API (see docs/SENSORS.md).
 *
 * Calls safeBmeTemp()/safeBmeHumidity()/safeBmePressureHpa()/
 * safeBmeAltitudeFt() (each of which performs a live BME280 I2C read),
 * plus system-health reads (ESP32 die temperature, heap, SD free/used
 * space, WiFi RSSI). Does NOT read CCS811 eCO2/TVOC - callers read those
 * directly from the `cached_co2`/`cached_voc` globals, which are only
 * ever written from the main `loop()` (never from a route handler).
 *
 * Called from both `loop()`-context code (logStats(), the 15s WebSocket
 * stats push) and from the `/stats` ESPAsyncWebServer route handler
 * running on the AsyncTCP task - safe in both places for the same
 * reason as safeBmeTemp(): the underlying `Wire` calls are serialized by
 * the Arduino-ESP32 I2C driver, at the cost of possible brief blocking
 * if the bus is already in use by the other task.
 *
 * @return A populated SensorData snapshot. Individual fields fall back
 *         to their last-known-good cached values if the corresponding
 *         live read failed validation (see the safeBme*() functions).
 */
SensorData readSensors();

/**
 * @brief Load persisted per-sensor retirement state from
 *        `/sensor_health.json` on the SD card.
 *
 * Call once at boot, after SD is mounted and before the sensor task loop
 * starts producing reads that depend on `bmeHealth`/`ccsHealth.retired`.
 * Not I2C-related; touches SD only. Not safe to call concurrently with
 * saveSensorHealth() from another task (no locking around the SD file).
 *
 * @pre SD card mounted.
 * @return void. On any read/parse failure the existing in-memory
 *         `bmeHealth`/`ccsHealth` defaults (not retired) are left as-is.
 */
static void loadSensorHealth();

/**
 * @brief Persist current per-sensor retirement state to
 *        `/sensor_health.json` using the tmp+bak+rename pattern used
 *        elsewhere in this codebase for crash-safe SD writes.
 *
 * Called from evalSensorHealth() (main loop, every 5-minute logStats()
 * cycle) and from the admin "un-retire" action
 * (`/admin/sensor-health` POST handler, AsyncTCP task). Not I2C-related;
 * touches SD only.
 *
 * @pre SD card mounted.
 * @return void. Logs via logError("sensor", ...) on tmp-file or rename
 *         failure and leaves the previous on-disk file intact.
 */
static void saveSensorHealth();

/**
 * @brief Evaluate BME280/CCS811 degradation each logStats() cycle and
 *        transition a sensor to "retired" after sustained failure.
 *
 * Called once per 5-minute logStats() cycle from the main loop. Advances
 * `consecutive_bad` for whichever sensors are degraded (per
 * bmeDegraded()/ccsDegraded()), resets it on a healthy cycle, and - once
 * `consecutive_bad` reaches `SENSOR_RETIRE_THRESHOLD` (30 cycles, ~2.5
 * hours) - marks the sensor retired, persists via saveSensorHealth(),
 * and emits a chronicle event via emitChronicleSensorRetired(). Not
 * intended to be called from a route handler.
 *
 * @return void.
 */
static void evalSensorHealth();

/**
 * @brief Notify the Worker (via the outbound WebSocket relay) that a
 *        sensor has just transitioned to "retired".
 *
 * Fires once per retirement transition, from evalSensorHealth() in the
 * main loop. No-op if the WebSocket relay isn't currently connected.
 *
 * @param sensor Human-readable sensor name as emitted in the chronicle
 *               event payload, e.g. "BME280" or "CCS811".
 * @param retireUnix Unix timestamp of the retirement transition, as
 *                    recorded in the corresponding SensorHealth.
 * @return void.
 */
static void emitChronicleSensorRetired(const char* sensor, uint32_t retireUnix);

/**
 * @brief Bit-bang an I2C bus recovery sequence and re-initialize both
 *        sensors after a suspected wedged bus.
 *
 * Called from the main loop only, when both BME280 and CCS811 are
 * simultaneously degraded (bmeDegraded() && ccsDegraded()) - a pattern
 * that typically indicates a stuck/held I2C line rather than two
 * independent sensor failures. Ends the `Wire` peripheral, manually
 * toggles SCL up to 9 times to release a slave holding SDA low, then
 * restarts `Wire` and re-runs `bme.begin(0x76)` / `ccs.begin()`. Rate
 * limited internally (a cooldown) so it cannot thrash the bus. Not safe
 * to call from a route handler while the main loop may also be driving
 * the bus; this is a "sensor task loop only" operation.
 *
 * @return void.
 */
static void tryI2cRecovery();

#endif // HELLOESP_SENSORS_H
