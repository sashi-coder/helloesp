#ifndef HELLOESP_BOARD_PINS_H
#define HELLOESP_BOARD_PINS_H

// Board-specific I2C pin assignments for HelloESP.
//
// Not yet wired into any I2C init calls in src/ -- this header exists so a
// follow-up driver task can pick these up when the second board target
// (esp32-s3-devkitc1) needs a non-default I2C bus mapping.

#if defined(ARDUINO_ESP32S3_DEV)
// ESP32-S3-DevKitC-1: silkscreened default I2C pins.
#define HELLOESP_I2C_SDA 8
#define HELLOESP_I2C_SCL 9
#else
// esp32doit-devkit-v1 (and any other board without an explicit mapping
// above): fall back to Wire's default pin selection (-1 means "use board
// defaults").
#define HELLOESP_I2C_SDA -1
#define HELLOESP_I2C_SCL -1
#endif

#endif // HELLOESP_BOARD_PINS_H
