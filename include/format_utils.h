// format_utils.h — portable, hardware-independent utility functions
// shared between firmware (src/main.cpp) and host-side unit tests.
//
// Rules:
//   - No #include <Arduino.h> or any ESP32/AVR-specific header.
//   - No dynamic allocation; callers supply output buffers.
//   - All functions are pure (no global state, no I/O).
//
// Copyright (c) 2022-2026 Kristian Kramer (Tech1k)
// Distributed under the MIT software license

#pragma once

#include <stddef.h>   // size_t
#include <stdint.h>   // uint32_t
#include <stdio.h>    // snprintf
#include <string.h>   // strlen

// ---------------------------------------------------------------------------
// formatUptimeSecs
//
// Converts a raw uptime value in seconds into a human-readable string of the
// form "Xd Xh Xm Xs", omitting leading zero components (except the seconds
// component, which is always shown).
//
// Examples:
//   0        -> "0s"
//   61       -> "1m 1s"
//   3661     -> "1h 1m 1s"
//   90061    -> "1d 1h 1m 1s"
//
// This mirrors the output format produced by the Uptime Library's
// uptime_formatter::getUptime() used in the firmware, but accepts a plain
// uint32_t so it can be exercised in host-side tests without hardware.
//
// Parameters:
//   secs   - uptime in seconds
//   buf    - caller-supplied output buffer
//   buflen - size of buf (recommend >= 32)
//
// Returns the number of characters written (excluding the NUL terminator),
// same contract as snprintf.
// ---------------------------------------------------------------------------
static inline int formatUptimeSecs(uint32_t secs, char* buf, size_t buflen) {
    if (!buf || buflen == 0) return 0;

    uint32_t d = secs / 86400u;
    uint32_t h = (secs % 86400u) / 3600u;
    uint32_t m = (secs % 3600u)  / 60u;
    uint32_t s = secs % 60u;

    int written = 0;
    if (d > 0) {
        written += snprintf(buf + written, buflen - (size_t)written, "%ud ", d);
    }
    if (h > 0 || d > 0) {
        written += snprintf(buf + written, buflen - (size_t)written, "%uh ", h);
    }
    if (m > 0 || h > 0 || d > 0) {
        written += snprintf(buf + written, buflen - (size_t)written, "%um ", m);
    }
    written += snprintf(buf + written, buflen - (size_t)written, "%us", s);

    return written;
}

// ---------------------------------------------------------------------------
// isValidGuestbookEntry
//
// Returns non-zero (true) when both the name and message fields satisfy the
// guestbook submission constraints enforced by the web server:
//
//   name    : 1..32 characters (after trim, before sanitization)
//   message : 1..200 characters (after trim, before sanitization)
//
// Mirrors the check at src/main.cpp line ~5941:
//   if (name.length() == 0 || name.length() > 32 ||
//       message.length() == 0 || message.length() > 200)
//
// Parameters:
//   name    - pointer to name string (need not be NUL-terminated if nameLen given)
//   nameLen - byte length of name (pass strlen(name) for C strings)
//   msg     - pointer to message string
//   msgLen  - byte length of message
// ---------------------------------------------------------------------------
static inline int isValidGuestbookEntry(const char* name, size_t nameLen,
                                        const char* msg,  size_t msgLen) {
    if (!name || nameLen == 0 || nameLen > 32) return 0;
    if (!msg  || msgLen  == 0 || msgLen  > 200) return 0;
    return 1;
}

// ---------------------------------------------------------------------------
// isValidCrockfordId
//
// Returns non-zero (true) when s is exactly 8 characters of Crockford
// base32: digits 0-9 plus lowercase a-z excluding i, l, o, u.
//
// Mirrors the isValidCrockfordId() function in src/main.cpp (line ~2026).
// Extracted here so it can be unit-tested without the Arduino runtime.
//
// Parameters:
//   s   - pointer to the candidate string (need not be NUL-terminated)
//   len - number of characters to examine
// ---------------------------------------------------------------------------
static inline int isValidCrockfordId(const char* s, int len) {
    if (!s || len != 8) return 0;
    for (int i = 0; i < 8; i++) {
        char c = s[i];
        int digit  = (c >= '0' && c <= '9');
        int letter = (c >= 'a' && c <= 'z') && c != 'i' && c != 'l' && c != 'o' && c != 'u';
        if (!(digit || letter)) return 0;
    }
    return 1;
}
