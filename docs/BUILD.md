# Build System Reference

This document covers the PlatformIO build pipeline, static-analysis configuration, and library dependencies for HelloESP. It is intended for contributors who want to understand why `pio check` behaves the way it does, why the site serves gzip-compressed assets, and how to reproduce CI checks locally.

---

## 1. Asset pipeline — `pre:scripts/gzip_assets.py`

`platformio.ini` registers the script as a **pre-build** extra script:

```ini
extra_scripts = pre:scripts/gzip_assets.py
```

### What the script does

Before the compiler runs, `scripts/gzip_assets.py` walks the `data/` directory and produces a gzip-compressed copy (`.html.gz`) of every `.html` file it finds. Compression is performed at level 9 (maximum) and the gzip `mtime` field is forced to zero so that rebuilding from identical source bytes always produces a bit-for-bit identical `.gz` file — this keeps the output deterministic regardless of when the build runs.

The script uses a **content-based skip check** rather than a file-modification-time check: it reads the CRC32 stored in the gzip trailer of the existing `.gz` file (the last 8 bytes of any RFC 1952-compliant gzip stream record the uncompressed data's CRC32) and compares it against a freshly computed CRC32 of the source `.html` file. If they match, the file is already up to date and is left untouched. This approach is robust against anything that changes a file's `mtime` without changing its content (e.g. a checkout, a `touch`, or a partial prior run).

Writes are atomic: the script compresses into a `.html.gz.tmp` temporary file and then renames it over the final `.html.gz` destination. If the process is interrupted mid-compress, the incomplete temporary file is detected and removed on the next run, so a hard-killed build never leaves a corrupt `.gz` that would appear current on the next invocation.

The script also performs a cleanup sweep before regenerating anything: orphaned `.gz` files whose corresponding `.html` source has been deleted are removed, and any stale `.html.gz.tmp` temporaries left by a previously interrupted run are cleaned up.

The script is also runnable standalone outside of PlatformIO:

```
python3 scripts/gzip_assets.py
```

### Why it is a pre-script, not a post-script

The compressed `.gz` files are part of the SPIFFS/LittleFS filesystem image that PlatformIO packages into the firmware. That image is assembled from the `data/` directory **during** the build, so the `.gz` files must exist before compilation begins. Registering the script as `pre:` guarantees it runs before PlatformIO touches `data/`; a `post:` script would run after the image had already been built, meaning the compressed files would only appear in the *next* build.

### Why gzip at all

The ESP32 serves HTML pages over a WebSocket relay to browsers. An uncompressed HTML page can exceed 90 KB; at that size, LWIP's pbuf pool can become saturated under LAN-direct load, which cascades into WebSocket write failures. The gzip-compressed versions are roughly 22 KB — small enough to keep the pool clear. The firmware's `beginResponseGzipOrRaw()` helper sends the `.gz` file with a `Content-Encoding: gzip` response header when one is present, and falls back transparently to the uncompressed file if no `.gz` exists, so the script is a performance optimisation rather than a hard build requirement.

---

## 2. Static analysis — `check_flags` suppressions

Static analysis is provided by cppcheck, invoked via `pio check`. The following suppressions are configured in `[env:esp32doit-devkit-v1]`:

```ini
check_flags =
  cppcheck: --suppress=unusedFunction --suppress=cstyleCast --suppress=variableScope --suppress=*:.pio/libdeps/* --suppress=preprocessorErrorDirective
```

### `unusedFunction`

cppcheck has no visibility into the Arduino runtime's implicit call to `setup()` and `loop()` — from a static-analysis perspective those entry points look like they are never called, so every translation unit that defines them would generate a spurious warning. Suppressing this check avoids noise that would drown out genuine findings.

### `cstyleCast`

C-style casts (e.g. `(uint8_t)value`) are idiomatic in Arduino and ESP-IDF library code and appear throughout the codebase as a result. Fixing them all would require a broad mechanical refactor with no correctness benefit at this stage, so the warning is suppressed until a deliberate cleanup pass is planned.

### `variableScope`

cppcheck flags variables that could be declared in a narrower scope. These are low-risk readability suggestions rather than correctness issues, and addressing them across the codebase would produce a large diff with no functional change. The suppression keeps the check output focused on actionable findings.

### `*:.pio/libdeps/*`

The `.pio/libdeps/` directory contains third-party library source fetched by PlatformIO at build time. Defects in that code are not ours to fix, and the volume of findings from vendored headers would make it impractical to spot issues in the project's own source. This suppression silences all cppcheck messages whose file path falls under `.pio/libdeps/`.

### `preprocessorErrorDirective`

Some third-party headers contain `#error` directives inside `#if` guards that are only reachable when a specific platform macro is not defined. cppcheck evaluates preprocessor branches differently from the actual compiler and can trigger these directives even when the real build would not. Suppressing `preprocessorErrorDirective` prevents these false positives from appearing as errors in the check output.

---

## 3. How to run checks locally

The CI check command is derived from two settings in `platformio.ini`:

```ini
check_skip_packages = yes   ; do not analyse .pio/libdeps/ packages
check_src_filters = +<src/> ; only check files under src/
```

To reproduce the CI check exactly:

```sh
pio check -e esp32doit-devkit-v1
```

PlatformIO reads `check_skip_packages` and `check_src_filters` from `platformio.ini` automatically, so no extra flags are needed on the command line. The check will analyse only the files under `src/`, skip the vendored library packages, and apply all the suppressions listed in `check_flags`.

---

## 4. Library dependencies

All dependencies are declared in `platformio.ini` under `lib_deps`:

| Library | Version constraint | Role |
|---|---|---|
| `ESP32Async/ESPAsyncWebServer` | `^3.11.0` | Async HTTP server that drives the web frontend served over the LAN |
| `ESP32Async/AsyncTCP` | `^3.4.10` | Underlying async TCP layer required by ESPAsyncWebServer |
| `yiannisbourkelis/Uptime Library` | `^1.0.0` | Tracks device uptime, surfaced as a stat on the web dashboard |
| `adafruit/Adafruit SSD1306` | `^2.5.16` | Driver for the SSD1306-based OLED display attached to the ESP32 |
| `adafruit/Adafruit GFX Library` | `^1.12.5` | Core graphics primitives required by the SSD1306 driver |
| `adafruit/Adafruit BME280 Library` | `^2.3.0` | Driver for the BME280 environmental sensor (temperature, humidity, pressure) |
| `adafruit/Adafruit Unified Sensor` | `^1.1.15` | Abstraction layer required by Adafruit sensor drivers (BME280, CCS811) |
| `adafruit/Adafruit CCS811 Library` | `^1.1.3` | Driver for the CCS811 air-quality sensor (eCO₂ and TVOC readings) |
| `adafruit/RTClib` | `^2.1.4` | Real-time clock library used to track and display the current time |
