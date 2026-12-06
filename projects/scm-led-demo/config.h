#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <FastLED.h>


// ==============================================================
//   CONFIGURABLE PARAMETERS FOR DEMO
// ==============================================================

constexpr uint8_t SEGMENT_LENGTHS[] = {4, 8, 14, 7};
constexpr uint8_t MAX_LED_STRIP_LENGTH = 33;        // Total length MUST equal total sum of segment lengths

constexpr uint32_t SEG_COLOR = 0x0040FF;           // Segment colour in RRGGBB format

constexpr uint8_t AMBIENT_PWM_OPEN = 200;          // Ambient open brightness (Range: [0, 255])
constexpr uint8_t AMBIENT_PWM_DIM = 30;            // Dim ambient brightness while awaiting opening
constexpr uint8_t AMBIENT_PWM_CLOSED = 10;         // Ambient brightness when the cycle is idle

constexpr uint8_t SEGMENT_PWM_OPEN = 220;           // P2L open brightness (Range: [0, 255])
constexpr uint8_t SEGMENT_PWM_DIM = 60;            // Dim P2L brightness while awaiting door opening

constexpr uint8_t SEGMENT_BLINK_LOW_PERCENT = 80; // Low blink phase as a percentage of the fading maximum
constexpr uint32_t SEGMENT_FLASH_MS = 0;       // Complete high/low cycle; 0 disables blinking

constexpr bool USE_DOOR_SENSOR = true;           // Door controls full brightness; latch closure always ends the cycle

constexpr uint32_t SEGMENT_FADE_MS = 1500;         // Fade on/off duration for P2L
constexpr uint32_t AMBIENT_FADE_MS = 1500;         // Fade on/off duration for ambient lights

constexpr uint32_t UNLOCK_TIMEOUT_MS = 10000;     // Maximum continuous unlock drive; presses do not extend it

constexpr uint32_t CLOSE_LIGHTS_OFF_DELAY = 600;   // Delay in ms after latch closure to return to closed lighting

constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;
constexpr uint32_t SENSOR_DEBOUNCE_MS = 30;

// ==============================================================
//   FADE PROFILES
// ==============================================================

constexpr uint8_t SEGMENT_FADE_PROFILE = 2;
constexpr uint8_t AMBIENT_FADE_PROFILE = 2;

// All samples span the fade duration. Values are interpolated and then
// mapped between the current brightness and the requested brightness.
// Decreasing fades traverse the selected profile backward.
// 0: linear; 1: ease-in-out; 2: curve_quartic_1.
constexpr uint8_t FADE_PROFILES[][75] = {
    {
          0,   3,   7,  10,  14,  17,  21,  24,  28,  31,  34,  38,  41,  45,  48,
         52,  55,  59,  62,  65,  69,  72,  76,  79,  83,  86,  90,  93,  96, 100,
        103, 107, 110, 114, 117, 121, 124, 128, 131, 134, 138, 141, 145, 148, 152,
        155, 159, 162, 165, 169, 172, 176, 179, 183, 186, 190, 193, 196, 200, 203,
        207, 210, 214, 217, 221, 224, 227, 231, 234, 238, 241, 245, 248, 252, 255
    },
    {
          0,   0,   0,   0,   0,   0,   1,   1,   1,   2,   3,   3,   4,   6,   7,
          8,  10,  12,  15,  17,  20,  23,  27,  31,  35,  39,  44,  50,  55,  61,
         68,  75,  82,  90,  99, 108, 117, 128, 138, 147, 156, 165, 173, 180, 187,
        194, 200, 205, 211, 216, 220, 224, 228, 232, 235, 238, 240, 243, 245, 247,
        248, 249, 251, 252, 252, 253, 254, 254, 254, 255, 255, 255, 255, 255, 255
    },
    {
          0,   0,   0,   1,   1,   1,   1,   1,   1,   2,   2,   2,   3,   3,   4,
          4,   5,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,  16,  17,  19,
         21,  23,  25,  27,  29,  32,  35,  37,  40,  43,  47,  50,  54,  58,  62,
         66,  71,  75,  80,  86,  91,  97, 103, 109, 116, 122, 130, 137, 145, 153,
        161, 170, 179, 189, 199, 209, 220, 231, 242, 254, 255, 255, 255, 255, 255
    }
};

// ==============================================================
//   Other Config
// ==============================================================

// Pinout
constexpr uint8_t BUTTON_PIN = 4;
constexpr uint8_t DATA_PIN = 1;
constexpr uint8_t PWM_LED_PIN = 0;
constexpr uint8_t DOOR_PIN = 6;
constexpr uint8_t LATCH_PIN = 5;
constexpr uint8_t LOCK_PIN = 7;
constexpr uint8_t HEARTBEAT_PIN = 8;

// Sense
constexpr bool DOOR_CLOSED_HIGH = true;
constexpr bool LATCH_CLOSED_HIGH = true;
constexpr bool LOCK_ACTIVE_HIGH = true;
constexpr bool HEARTBEAT_ACTIVE_HIGH = false;

constexpr EOrder COLOR_ORDER = GRB;
constexpr size_t SEGMENT_COUNT = sizeof(SEGMENT_LENGTHS) / sizeof(SEGMENT_LENGTHS[0]);
constexpr uint32_t LED_REFRESH_MS = 20;

constexpr uint32_t HEARTBEAT_HALF_PERIOD_MS = 250;
constexpr uint32_t SERIAL_BAUD = 115200;

constexpr size_t FADE_PROFILE_COUNT = sizeof(FADE_PROFILES) / sizeof(FADE_PROFILES[0]);
constexpr size_t FADE_PROFILE_SAMPLE_COUNT = sizeof(FADE_PROFILES[0]) / sizeof(FADE_PROFILES[0][0]);


constexpr bool validSegments(size_t i = 0, size_t total = 0) {
    return i == SEGMENT_COUNT ? total == MAX_LED_STRIP_LENGTH
        : SEGMENT_LENGTHS[i] > 0 && validSegments(i + 1, total + SEGMENT_LENGTHS[i]);
}
static_assert(SEGMENT_COUNT > 0 && validSegments(), "Invalid segment lengths");
static_assert(SEGMENT_FADE_PROFILE < FADE_PROFILE_COUNT, "Invalid segment profile");
static_assert(AMBIENT_FADE_PROFILE < FADE_PROFILE_COUNT, "Invalid ambient profile");
static_assert(AMBIENT_PWM_DIM <= AMBIENT_PWM_OPEN, "Dim exceeds ambient maximum");
static_assert(AMBIENT_PWM_CLOSED <= AMBIENT_PWM_OPEN, "Closed exceeds ambient maximum");
static_assert(SEGMENT_PWM_DIM <= SEGMENT_PWM_OPEN, "Segment dim exceeds maximum");
static_assert(SEGMENT_BLINK_LOW_PERCENT <= 100, "Blink percentage must be 0-100");
static_assert(SEGMENT_FLASH_MS == 0 || SEGMENT_FLASH_MS >= 2, "Blink cycle must be 0 or at least 2 ms");
static_assert(LED_REFRESH_MS > 0 && HEARTBEAT_HALF_PERIOD_MS > 0, "Invalid update interval");
static_assert(UNLOCK_TIMEOUT_MS > 0, "Unlock timeout must be positive");
static_assert(SEGMENT_FADE_MS <= INT32_MAX && AMBIENT_FADE_MS <= INT32_MAX
    && UNLOCK_TIMEOUT_MS <= INT32_MAX && CLOSE_LIGHTS_OFF_DELAY <= INT32_MAX
    && SEGMENT_FLASH_MS <= INT32_MAX, "Runtime durations must fit the supported range");

#endif