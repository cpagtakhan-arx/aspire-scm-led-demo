#include "config.h"
#include <esp_system.h>
#include <driver/gpio.h>

struct DebouncedInput {
    uint8_t pin;
    bool activeHigh;
    bool active = false;
    bool raw = false;
    uint32_t changedAt = 0;

    DebouncedInput(uint8_t p, bool high) : pin(p), activeHigh(high) {}

    void begin(uint8_t mode, uint32_t now) {
        pinMode(pin, mode);
        active = raw = (digitalRead(pin) == (activeHigh ? HIGH : LOW));
        changedAt = now;
    }

    bool update(uint32_t now, uint32_t debounceMs) {
        bool reading = (digitalRead(pin) == (activeHigh ? HIGH : LOW));
        if (reading != raw) {
            raw = reading;
            changedAt = now;
        }
        if (active == raw || uint32_t(now - changedAt) < debounceMs) return false;
        active = raw;
        return true;
    }
};

struct Fade {
    const uint32_t duration;
    const uint8_t profile;
    uint16_t value = 0, from = 0; // Brightness in 1/256 steps until output.
    uint8_t target = 0;
    uint32_t startedAt = 0;

    Fade(uint32_t ms, uint8_t p) : duration(ms), profile(p) {}

    void update(uint32_t now) {
        uint32_t elapsed = now - startedAt;
        uint16_t end = uint16_t(target) * 256;
        if (elapsed >= duration || from == end) {
            value = from = end;
            return;
        }

        uint16_t position =
            uint64_t(elapsed) * (FADE_PROFILE_SAMPLE_COUNT - 1) * 256 / duration;
        bool decreasing = end < from;
        if (decreasing) {
            position = (FADE_PROFILE_SAMPLE_COUNT - 1) * 256 - position;
        }

        size_t index = position >> 8;
        uint16_t fraction = position & 255;
        uint16_t curve = uint16_t(FADE_PROFILES[profile][index]) * 256;
        if (fraction != 0) {
            curve = FADE_PROFILES[profile][index] * (256 - fraction)
                  + FADE_PROFILES[profile][index + 1] * fraction;
        }
        if (decreasing) curve = 255 * 256 - curve;

        value = from + (int64_t(end) - from) * curve / (255 * 256);
    }

    void set(uint8_t next, uint32_t now) {
        update(now);
        if (next == target) return;
        from = value;
        target = next;
        startedAt = now;
        update(now);
    }
};

enum class State { IDLE, WAIT_LATCH, WAIT_DOOR, FULL, CLOSE_DELAY };
State state = State::IDLE;

DebouncedInput button(BUTTON_PIN, false);
DebouncedInput door(DOOR_PIN, DOOR_CLOSED_HIGH);
DebouncedInput latch(LATCH_PIN, LATCH_CLOSED_HIGH);

Fade segment(DEFAULT_SEGMENT_FADE_MS, DEFAULT_SEGMENT_FADE_PROFILE);
Fade ambient(DEFAULT_AMBIENT_FADE_MS, DEFAULT_AMBIENT_FADE_PROFILE);
CRGB leds[MAX_LED_STRIP_LENGTH];

int selectedSegment = -1;
uint32_t closedAt = 0;
uint32_t unlockRequestedAt = 0;
uint32_t segmentFlashStartedAt = 0;
uint32_t lastRefresh = 0, lastHeartbeat = 0;
bool buttonArmed = false, heartbeat = false;
bool unlockDriving = false;
bool closeWasFull = false;

void driveUnlock(bool active) {
    unlockDriving = active;
    digitalWrite(LOCK_PIN, (active == LOCK_ACTIVE_HIGH) ? HIGH : LOW);
}

void setLightTargets(uint32_t now) {
    bool full = state == State::FULL
             || (state == State::CLOSE_DELAY && closeWasFull);

    ambient.set(state == State::IDLE ? AMBIENT_PWM_CLOSED
                : full ? DEFAULT_AMBIENT_PWM_MAX : AMBIENT_PWM_DIM, now);

    segment.set(state == State::IDLE || selectedSegment < 0 ? 0
                : full || !USE_DOOR_SENSOR
                    ? DEFAULT_SEGMENT_PWM_MAX : SEGMENT_PWM_DIM, now);
}

void startFull(uint32_t now) {
    state = State::FULL;
    setLightTargets(now);
    Serial.println("Full lighting; waiting for latch closure");
}

void lightsOff(uint32_t now) {
    state = State::IDLE;
    segment.set(0, now);
    ambient.set(AMBIENT_PWM_CLOSED, now);
    Serial.println("Returning to closed lighting");
}

void shortPress(uint32_t now) {
    // Fresh presses always request unlocking; never extend continuous driver on-time.
    if (!unlockDriving) unlockRequestedAt = now;
    driveUnlock(true);
    Serial.println("Requesting to open lock");

    if (latch.active) {
        state = State::WAIT_LATCH;
    }

    // Reuse a still-fading segment rather than abruptly switching LEDs.
    if (selectedSegment < 0) {
        selectedSegment = esp_random() % SEGMENT_COUNT;
        segmentFlashStartedAt = now;
    }

    setLightTargets(now);
    Serial.print("Selected segment ");
    Serial.println(selectedSegment + 1);
}

uint16_t blinkBrightness(uint16_t ceiling, uint32_t elapsed, uint32_t cycle) {
    if (cycle == 0 || elapsed % cycle < cycle / 2) return ceiling;
    return uint32_t(ceiling) * SEGMENT_BLINK_LOW_PERCENT / 100;
}

void renderLights(uint32_t now) {
    if (uint32_t(now - lastRefresh) < LED_REFRESH_MS) return;
    lastRefresh = now;
    segment.update(now);
    ambient.update(now);

    fill_solid(leds, MAX_LED_STRIP_LENGTH, CRGB::Black);
    if (selectedSegment >= 0) {
        size_t offset = 0;
        for (int i = 0; i < selectedSegment; ++i) {
            offset += SEGMENT_LENGTHS[i];
        }

        uint16_t brightness = blinkBrightness(
            segment.value, uint32_t(now - segmentFlashStartedAt), SEGMENT_FLASH_MS);

        CRGB colour;
        colour.r = (uint32_t(DEFAULT_COLOUR.r) * brightness + 32640) / 65280;
        colour.g = (uint32_t(DEFAULT_COLOUR.g) * brightness + 32640) / 65280;
        colour.b = (uint32_t(DEFAULT_COLOUR.b) * brightness + 32640) / 65280;

        fill_solid(leds + offset, SEGMENT_LENGTHS[selectedSegment], colour);
    }

    FastLED.show();
    analogWrite(PWM_LED_PIN, (ambient.value + 128) / 256);

    if (segment.target == 0 && segment.value == 0) selectedSegment = -1;
}

void setup() {
    // Preload inactive before enabling output, including active-low drivers.
    gpio_set_level(static_cast<gpio_num_t>(LOCK_PIN), LOCK_ACTIVE_HIGH ? LOW : HIGH);
    pinMode(LOCK_PIN, OUTPUT);

    pinMode(PWM_LED_PIN, OUTPUT);
    analogWrite(PWM_LED_PIN, 0);
    pinMode(HEARTBEAT_PIN, OUTPUT);
    digitalWrite(HEARTBEAT_PIN, HEARTBEAT_ACTIVE_HIGH ? LOW : HIGH);

    Serial.begin(SERIAL_BAUD);
    FastLED.addLeds<WS2812B, DATA_PIN, COLOR_ORDER>(leds, MAX_LED_STRIP_LENGTH);
    FastLED.setBrightness(255);
    FastLED.clear(true);

    uint32_t now = millis();
    button.begin(INPUT_PULLUP, now);
    door.begin(INPUT_PULLUP, now);
    latch.begin(INPUT_PULLUP, now);

    buttonArmed = !button.active; // Release a boot-held button before use.
    lastRefresh = lastHeartbeat = now;

    Serial.println("Started; unlock driver off");
    Serial.print("Door ");
    Serial.println(door.active ? "closed" : "open");
    Serial.println(latch.active ? "Latch closed" : "Latch opened");

    if (!latch.active) {
        state = USE_DOOR_SENSOR ? State::WAIT_DOOR : State::FULL;
        if (state == State::FULL || !door.active) startFull(now);
        else setLightTargets(now);
    } else {
        setLightTargets(now);
    }
}

void loop() {
    uint32_t now = millis();
    bool buttonChanged = button.update(now, BUTTON_DEBOUNCE_MS);
    bool doorChanged = door.update(now, SENSOR_DEBOUNCE_MS);

    if (doorChanged) {
        Serial.print("Door ");
        Serial.println(door.active ? "closed" : "open");
    }

    bool latchChanged = latch.update(now, SENSOR_DEBOUNCE_MS);
    if (latchChanged) {
        Serial.println(latch.active ? "Latch closed" : "Latch opened");
    }

    if (state == State::IDLE && !latch.active) {
        state = USE_DOOR_SENSOR ? State::WAIT_DOOR : State::FULL;
        if (state == State::FULL) startFull(now);
        else setLightTargets(now);
    }

    if (state == State::WAIT_LATCH && !latch.active) {
        if (USE_DOOR_SENSOR) {
            state = State::WAIT_DOOR;
            setLightTargets(now);
            Serial.println("Waiting for door opening");
        } else {
            startFull(now);
        }
    }

    if ((state == State::WAIT_DOOR || state == State::FULL) && latch.active) {
        closeWasFull = state == State::FULL;
        state = State::CLOSE_DELAY;
        closedAt = now;
        Serial.println("Latch closed; lights-off delay started");
    } else if (state == State::WAIT_DOOR && !door.active) {
        startFull(now);
    } else if (state == State::CLOSE_DELAY && !latch.active) {
        if (closeWasFull || !USE_DOOR_SENSOR || !door.active) {
            startFull(now);
        } else {
            state = State::WAIT_DOOR;
            setLightTargets(now);
        }
    }

    if (!button.active) {
        buttonArmed = true;
    } else if (buttonArmed && buttonChanged) {
        shortPress(now);
    }

    if (!latch.active) driveUnlock(false);

    if (unlockDriving
        && uint32_t(now - unlockRequestedAt) >= UNLOCK_TIMEOUT_MS) {
        driveUnlock(false);
        Serial.println("ERROR: Latch did not open before unlock timeout; driver off");

        if (latch.active) {
            closeWasFull = false;
            state = State::CLOSE_DELAY;
            closedAt = now;
        }
    }

    if (state == State::CLOSE_DELAY
        && uint32_t(now - closedAt) >= CLOSE_LIGHTS_OFF_DELAY_MS) {
        lightsOff(now);
    }

    renderLights(now);

    if (uint32_t(now - lastHeartbeat) >= HEARTBEAT_HALF_PERIOD_MS) {
        lastHeartbeat = now;
        heartbeat = !heartbeat;
        digitalWrite(HEARTBEAT_PIN, (heartbeat == HEARTBEAT_ACTIVE_HIGH) ? HIGH : LOW);
    }
}