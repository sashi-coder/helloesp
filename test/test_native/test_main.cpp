// test/test_native/test_main.cpp
//
// Host-side Unity unit tests for pure, hardware-independent logic extracted
// from the helloesp firmware.  These run via `pio test -e native` without
// any ESP32 toolchain or hardware.
//
// Covered modules (all from include/format_utils.h):
//   - formatUptimeSecs()      : uptime duration formatting
//   - isValidGuestbookEntry() : guestbook name/message length validation
//   - isValidCrockfordId()    : 8-char Crockford base32 ID validation

#include <unity.h>
#include "format_utils.h"

// ---------------------------------------------------------------------------
// setUp / tearDown (required by Unity even if empty)
// ---------------------------------------------------------------------------
void setUp(void) {}
void tearDown(void) {}

// ---------------------------------------------------------------------------
// formatUptimeSecs tests
// ---------------------------------------------------------------------------

void test_uptime_zero_seconds(void) {
    char buf[32];
    formatUptimeSecs(0, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("0s", buf);
}

void test_uptime_seconds_only(void) {
    char buf[32];
    formatUptimeSecs(45, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("45s", buf);
}

void test_uptime_minutes_and_seconds(void) {
    char buf[32];
    formatUptimeSecs(61, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("1m 1s", buf);
}

void test_uptime_hours_minutes_seconds(void) {
    char buf[32];
    formatUptimeSecs(3661, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("1h 1m 1s", buf);
}

void test_uptime_days_hours_minutes_seconds(void) {
    char buf[32];
    formatUptimeSecs(90061, buf, sizeof(buf));
    // 90061 = 1d 1h 1m 1s
    TEST_ASSERT_EQUAL_STRING("1d 1h 1m 1s", buf);
}

void test_uptime_exact_one_day(void) {
    char buf[32];
    formatUptimeSecs(86400, buf, sizeof(buf));
    // 86400 = 1d 0h 0m 0s
    TEST_ASSERT_EQUAL_STRING("1d 0h 0m 0s", buf);
}

void test_uptime_exact_one_hour(void) {
    char buf[32];
    formatUptimeSecs(3600, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("1h 0m 0s", buf);
}

void test_uptime_exact_one_minute(void) {
    char buf[32];
    formatUptimeSecs(60, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("1m 0s", buf);
}

void test_uptime_large_value(void) {
    // 7 days + 23h + 59m + 59s = 691199 seconds
    char buf[32];
    formatUptimeSecs(691199, buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("7d 23h 59m 59s", buf);
}

// ---------------------------------------------------------------------------
// isValidGuestbookEntry tests
// ---------------------------------------------------------------------------

void test_guestbook_valid_entry(void) {
    TEST_ASSERT_TRUE(isValidGuestbookEntry("Alice", 5, "Hello world!", 12));
}

void test_guestbook_empty_name_rejected(void) {
    TEST_ASSERT_FALSE(isValidGuestbookEntry("", 0, "Hello", 5));
}

void test_guestbook_empty_message_rejected(void) {
    TEST_ASSERT_FALSE(isValidGuestbookEntry("Alice", 5, "", 0));
}

void test_guestbook_name_exactly_32_chars_accepted(void) {
    // 32 'a' characters — at the boundary, should be accepted
    const char* name32 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; // 32 chars
    TEST_ASSERT_EQUAL_INT(32, (int)strlen(name32));
    TEST_ASSERT_TRUE(isValidGuestbookEntry(name32, 32, "msg", 3));
}

void test_guestbook_name_33_chars_rejected(void) {
    // 33 'a' characters — one over the limit
    const char* name33 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; // 33 chars
    TEST_ASSERT_EQUAL_INT(33, (int)strlen(name33));
    TEST_ASSERT_FALSE(isValidGuestbookEntry(name33, 33, "msg", 3));
}

void test_guestbook_message_exactly_200_chars_accepted(void) {
    // Build a 200-char message
    char msg200[201];
    for (int i = 0; i < 200; i++) msg200[i] = 'x';
    msg200[200] = '\0';
    TEST_ASSERT_TRUE(isValidGuestbookEntry("Bob", 3, msg200, 200));
}

void test_guestbook_message_201_chars_rejected(void) {
    char msg201[202];
    for (int i = 0; i < 201; i++) msg201[i] = 'x';
    msg201[201] = '\0';
    TEST_ASSERT_FALSE(isValidGuestbookEntry("Bob", 3, msg201, 201));
}

void test_guestbook_null_name_rejected(void) {
    TEST_ASSERT_FALSE(isValidGuestbookEntry(nullptr, 5, "Hello", 5));
}

void test_guestbook_null_message_rejected(void) {
    TEST_ASSERT_FALSE(isValidGuestbookEntry("Alice", 5, nullptr, 5));
}

// ---------------------------------------------------------------------------
// isValidCrockfordId tests
// ---------------------------------------------------------------------------

void test_crockford_valid_id(void) {
    // All valid Crockford base32 chars: 0-9, a-z minus i, l, o, u
    TEST_ASSERT_TRUE(isValidCrockfordId("0123abcd", 8));
}

void test_crockford_valid_all_digits(void) {
    TEST_ASSERT_TRUE(isValidCrockfordId("01234567", 8));
}

void test_crockford_valid_all_letters(void) {
    // Valid letters: a-z minus i, l, o, u
    TEST_ASSERT_TRUE(isValidCrockfordId("abcdefgh", 8));
}

void test_crockford_wrong_length_short(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId("abc123", 6));
}

void test_crockford_wrong_length_long(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId("0123456789", 10));
}

void test_crockford_rejects_uppercase(void) {
    // Crockford IDs in this firmware are lowercase only
    TEST_ASSERT_FALSE(isValidCrockfordId("ABCDEFGH", 8));
}

void test_crockford_rejects_excluded_letter_i(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId("abcdiefg", 8));
}

void test_crockford_rejects_excluded_letter_l(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId("abcdlefg", 8));
}

void test_crockford_rejects_excluded_letter_o(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId("abcdoefg", 8));
}

void test_crockford_rejects_excluded_letter_u(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId("abcduefg", 8));
}

void test_crockford_rejects_special_chars(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId("abc!defg", 8));
}

void test_crockford_null_pointer(void) {
    TEST_ASSERT_FALSE(isValidCrockfordId(nullptr, 8));
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------
int main(void) {
    UNITY_BEGIN();

    // formatUptimeSecs
    RUN_TEST(test_uptime_zero_seconds);
    RUN_TEST(test_uptime_seconds_only);
    RUN_TEST(test_uptime_minutes_and_seconds);
    RUN_TEST(test_uptime_hours_minutes_seconds);
    RUN_TEST(test_uptime_days_hours_minutes_seconds);
    RUN_TEST(test_uptime_exact_one_day);
    RUN_TEST(test_uptime_exact_one_hour);
    RUN_TEST(test_uptime_exact_one_minute);
    RUN_TEST(test_uptime_large_value);

    // isValidGuestbookEntry
    RUN_TEST(test_guestbook_valid_entry);
    RUN_TEST(test_guestbook_empty_name_rejected);
    RUN_TEST(test_guestbook_empty_message_rejected);
    RUN_TEST(test_guestbook_name_exactly_32_chars_accepted);
    RUN_TEST(test_guestbook_name_33_chars_rejected);
    RUN_TEST(test_guestbook_message_exactly_200_chars_accepted);
    RUN_TEST(test_guestbook_message_201_chars_rejected);
    RUN_TEST(test_guestbook_null_name_rejected);
    RUN_TEST(test_guestbook_null_message_rejected);

    // isValidCrockfordId
    RUN_TEST(test_crockford_valid_id);
    RUN_TEST(test_crockford_valid_all_digits);
    RUN_TEST(test_crockford_valid_all_letters);
    RUN_TEST(test_crockford_wrong_length_short);
    RUN_TEST(test_crockford_wrong_length_long);
    RUN_TEST(test_crockford_rejects_uppercase);
    RUN_TEST(test_crockford_rejects_excluded_letter_i);
    RUN_TEST(test_crockford_rejects_excluded_letter_l);
    RUN_TEST(test_crockford_rejects_excluded_letter_o);
    RUN_TEST(test_crockford_rejects_excluded_letter_u);
    RUN_TEST(test_crockford_rejects_special_chars);
    RUN_TEST(test_crockford_null_pointer);

    return UNITY_END();
}
