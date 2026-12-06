#include "config.h"
#include <esp_system.h>
#include <driver/gpio.h>
#include <Preferences.h>
#include <cstring>
#include <cstdio>

struct Settings {
    uint32_t color = SEG_COLOR;
    uint32_t ambientClosed = AMBIENT_PWM_CLOSED;
    uint32_t ambientDim = AMBIENT_PWM_DIM;
    uint32_t ambientOpen = AMBIENT_PWM_OPEN;
    uint32_t segmentDim = SEGMENT_PWM_DIM;
    uint32_t segmentOpen = SEGMENT_PWM_OPEN;
    uint32_t blinkLowPercent = SEGMENT_BLINK_LOW_PERCENT;
    uint32_t flashMs = SEGMENT_FLASH_MS;
    uint32_t useDoor = USE_DOOR_SENSOR;
    uint32_t segmentFadeMs = SEGMENT_FADE_MS;
    uint32_t ambientFadeMs = AMBIENT_FADE_MS;
    uint32_t unlockTimeoutMs = UNLOCK_TIMEOUT_MS;
    uint32_t closeDelayMs = CLOSE_LIGHTS_OFF_DELAY;
    uint32_t segmentProfile = SEGMENT_FADE_PROFILE;
    uint32_t ambientProfile = AMBIENT_FADE_PROFILE;
};

Settings settings;
struct Property {
    const char* name;
    uint32_t Settings::*field;
    uint32_t minimum;
    uint32_t maximum;
};
const Property properties[] = {
    {"SEG_COLOR", &Settings::color, 0, 0xFFFFFF},
    {"AMBIENT_PWM_CLOSED", &Settings::ambientClosed, 0, 255},
    {"AMBIENT_PWM_DIM", &Settings::ambientDim, 0, 255},
    {"AMBIENT_PWM_OPEN", &Settings::ambientOpen, 0, 255},
    {"SEGMENT_PWM_DIM", &Settings::segmentDim, 0, 255},
    {"SEGMENT_PWM_OPEN", &Settings::segmentOpen, 0, 255},
    {"SEGMENT_BLINK_LOW_PERCENT", &Settings::blinkLowPercent, 0, 100},
    {"SEGMENT_FLASH_MS", &Settings::flashMs, 0, INT32_MAX},
    {"USE_DOOR_SENSOR", &Settings::useDoor, 0, 1},
    {"SEGMENT_FADE_MS", &Settings::segmentFadeMs, 0, INT32_MAX},
    {"AMBIENT_FADE_MS", &Settings::ambientFadeMs, 0, INT32_MAX},
    {"UNLOCK_TIMEOUT_MS", &Settings::unlockTimeoutMs, 1, INT32_MAX},
    {"CLOSE_LIGHTS_OFF_DELAY", &Settings::closeDelayMs, 0, INT32_MAX},
    {"SEGMENT_FADE_PROFILE", &Settings::segmentProfile, 0, FADE_PROFILE_COUNT - 1},
    {"AMBIENT_FADE_PROFILE", &Settings::ambientProfile, 0, FADE_PROFILE_COUNT - 1}
};
constexpr size_t PROPERTY_COUNT = sizeof(properties) / sizeof(properties[0]);

// Explicit declarations keep Arduino's generated prototypes behind these types.
const char* settingsError(const Settings& candidate);
bool savedSettings(Settings& candidate, bool save);
void applySettings(const Settings& next, uint32_t now);
void printProperty(const Property& property);
bool parseValue(const Property& property, const char* text, uint32_t& value);

const char* settingsError(const Settings& candidate) {
    for (const Property& property : properties) {
        uint32_t value = candidate.*(property.field);
        if (value < property.minimum || value > property.maximum) return "Value outside supported range";
    }
    if (candidate.flashMs == 1) return "SEGMENT_FLASH_MS must be 0 or at least 2";
    if (candidate.ambientDim > candidate.ambientOpen
        || candidate.ambientClosed > candidate.ambientOpen) return "Ambient dim/closed must not exceed open";
    if (candidate.segmentDim > candidate.segmentOpen) return "Segment dim must not exceed open";
    return nullptr;
}

bool savedSettings(Settings& candidate, bool save) {
    Preferences preferences;
    if (!preferences.begin("doorlight", false)) {
        Serial.println("ERROR: Cannot open Preferences; settings unchanged");
        return false;
    }
    // Explicit words avoid persisting compiler-dependent struct padding.
    uint32_t words[PROPERTY_COUNT + 1] = {1}; // Storage schema version.
    bool success = false;
    if (save) {
        for (size_t i = 0; i < PROPERTY_COUNT; ++i) words[i + 1] = candidate.*(properties[i].field);
        success = preferences.putBytes("config", words, sizeof(words)) == sizeof(words);
        Serial.println(success ? "OK: Config saved" : "ERROR: Config save failed");
    } else if (!preferences.isKey("config")) {
        Serial.println("No saved config; using config.h defaults");
    } else if (preferences.getBytesLength("config") != sizeof(words)
        || preferences.getBytes("config", words, sizeof(words)) != sizeof(words)
        || words[0] != 1) {
        Serial.println("ERROR: Invalid saved config; using config.h defaults");
    } else {
        Settings loaded;
        for (size_t i = 0; i < PROPERTY_COUNT; ++i) loaded.*(properties[i].field) = words[i + 1];
        const char* error = settingsError(loaded);
        if (error) {
            Serial.print("ERROR: Saved config rejected: ");
            Serial.println(error);
        } else {
            candidate = loaded;
            success = true;
            Serial.println("OK: Saved config loaded");
        }
    }
    preferences.end();
    return success;
}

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
    uint32_t duration;
    uint8_t profile;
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
        uint16_t position = uint64_t(elapsed) * (FADE_PROFILE_SAMPLE_COUNT - 1) * 256 / duration;
        bool decreasing = end < from;
        if (decreasing) position = (FADE_PROFILE_SAMPLE_COUNT - 1) * 256 - position;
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

    void configure(uint32_t ms, uint8_t p, uint32_t now) {
        if (ms == duration && p == profile) return;
        update(now);
        from = value;
        startedAt = now;
        duration = ms;
        profile = p;
        update(now);
    }
};

enum class State { IDLE, WAIT_LATCH, WAIT_DOOR, FULL, CLOSE_DELAY };
State state = State::IDLE;
DebouncedInput button(BUTTON_PIN, false);
DebouncedInput door(DOOR_PIN, DOOR_CLOSED_HIGH);
DebouncedInput latch(LATCH_PIN, LATCH_CLOSED_HIGH);
Fade segment(SEGMENT_FADE_MS, SEGMENT_FADE_PROFILE);
Fade ambient(AMBIENT_FADE_MS, AMBIENT_FADE_PROFILE);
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
    bool full = state == State::FULL || (state == State::CLOSE_DELAY && closeWasFull);
    ambient.set(state == State::IDLE ? settings.ambientClosed
                : full ? settings.ambientOpen : settings.ambientDim, now);
    segment.set(state == State::IDLE || selectedSegment < 0 ? 0
                : full || !settings.useDoor ? settings.segmentOpen : settings.segmentDim, now);
}

void startFull(uint32_t now) {
    state = State::FULL;
    setLightTargets(now);
    Serial.println("Full lighting; waiting for latch closure");
}

void lightsOff(uint32_t now) {
    state = State::IDLE;
    segment.set(0, now);
    ambient.set(settings.ambientClosed, now);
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
    return uint32_t(ceiling) * settings.blinkLowPercent / 100;
}

void renderLights(uint32_t now) {
    if (uint32_t(now - lastRefresh) < LED_REFRESH_MS) return;
    lastRefresh = now;
    segment.update(now);
    ambient.update(now);
    fill_solid(leds, MAX_LED_STRIP_LENGTH, CRGB::Black);
    if (selectedSegment >= 0) {
        size_t offset = 0;
        for (int i = 0; i < selectedSegment; ++i) offset += SEGMENT_LENGTHS[i];
        uint16_t brightness = blinkBrightness(segment.value,
            uint32_t(now - segmentFlashStartedAt), settings.flashMs);
        CRGB base(settings.color);
        CRGB colour;
        colour.r = (uint32_t(base.r) * brightness + 32640) / 65280;
        colour.g = (uint32_t(base.g) * brightness + 32640) / 65280;
        colour.b = (uint32_t(base.b) * brightness + 32640) / 65280;
        fill_solid(leds + offset, SEGMENT_LENGTHS[selectedSegment], colour);
    }
    FastLED.show();
    analogWrite(PWM_LED_PIN, (ambient.value + 128) / 256);
    if (segment.target == 0 && segment.value == 0) selectedSegment = -1;
}

void applySettings(const Settings& next, uint32_t now) {
    segment.configure(next.segmentFadeMs, next.segmentProfile, now);
    ambient.configure(next.ambientFadeMs, next.ambientProfile, now);
    if (next.flashMs != settings.flashMs) segmentFlashStartedAt = now;
    settings = next;
    if (state == State::WAIT_DOOR && !settings.useDoor && !latch.active) {
        startFull(now);
    } else {
        setLightTargets(now);
    }
}

void printProperty(const Property& property) {
    char output[72];
    uint32_t value = settings.*(property.field);
    if (property.field == &Settings::color) {
        snprintf(output, sizeof(output), "%s = #%06lX", property.name, (unsigned long)value);
    } else if (property.field == &Settings::useDoor) {
        snprintf(output, sizeof(output), "%s = %s", property.name, value ? "true" : "false");
    } else {
        snprintf(output, sizeof(output), "%s = %lu", property.name, (unsigned long)value);
    }
    Serial.println(output);
}

bool parseValue(const Property& property, const char* text, uint32_t& value) {
    bool color = property.field == &Settings::color;
    if (property.field == &Settings::useDoor) {
        if (strcmp(text, "true") == 0) { value = 1; return true; }
        if (strcmp(text, "false") == 0) { value = 0; return true; }
    }
    unsigned base = 10;
    if (color) {
        if (text[0] == '#') ++text;
        else if (strncmp(text, "0x", 2) == 0 || strncmp(text, "0X", 2) == 0) text += 2;
        else return false;
        if (strlen(text) != 6) return false;
        base = 16;
    }
    if (*text == '\0') return false;
    value = 0;
    for (; *text; ++text) {
        unsigned digit;
        if (*text >= '0' && *text <= '9') digit = *text - '0';
        else if (base == 16 && *text >= 'a' && *text <= 'f') digit = *text - 'a' + 10;
        else if (base == 16 && *text >= 'A' && *text <= 'F') digit = *text - 'A' + 10;
        else return false;
        if (digit > property.maximum || value > (property.maximum - digit) / base) return false;
        value = value * base + digit;
    }
    return value >= property.minimum && value <= property.maximum;
}

void serialCommand(char* line, uint32_t now) {
    char* context = nullptr;
    char* command = strtok_r(line, " \t", &context);
    if (!command) return;
    char* name = strtok_r(nullptr, " \t", &context);
    char* text = strtok_r(nullptr, " \t", &context);
    char* extra = strtok_r(nullptr, " \t", &context);
    if (!name || extra) {
        Serial.println("ERROR: Use GET <name|ALL>, SET <name> <value>, SAVE CONFIG or LOAD DEFAULTS");
        return;
    }
    if (!text && strcmp(command, "GET") == 0 && strcmp(name, "ALL") == 0) {
        for (const Property& property : properties) printProperty(property);
        return;
    }
    if (!text && strcmp(command, "SAVE") == 0 && strcmp(name, "CONFIG") == 0) {
        savedSettings(settings, true);
        return;
    }
    if (!text && strcmp(command, "LOAD") == 0 && strcmp(name, "DEFAULTS") == 0) {
        applySettings(Settings{}, now);
        Serial.println("OK: Defaults loaded into RAM; not saved");
        return;
    }
    for (const Property& property : properties) {
        if (strcmp(name, property.name) != 0) continue;
        if (strcmp(command, "GET") == 0 && !text) {
            printProperty(property);
            return;
        }
        if (strcmp(command, "SET") == 0 && text) {
            uint32_t value;
            if (!parseValue(property, text, value)) {
                Serial.println("ERROR: Invalid value or format; settings unchanged");
                return;
            }
            Settings candidate = settings;
            candidate.*(property.field) = value;
            const char* error = settingsError(candidate);
            if (error) {
                Serial.print("ERROR: ");
                Serial.println(error);
                return;
            }
            applySettings(candidate, now);
            printProperty(property);
            return;
        }
        Serial.println("ERROR: Use GET <name> or SET <name> <value>");
        return;
    }
    Serial.println("ERROR: Unknown command or property");
}

void handleSerial(uint32_t now) {
    static char line[96];
    static size_t length = 0;
    static bool overflow = false;
    // Bounded work keeps sensor monitoring and driver timeout responsive.
    for (unsigned count = 0; count < 64 && Serial.available(); ++count) {
        char ch = Serial.read();
        if (ch == '\r' || ch == '\n') {
            if (overflow) Serial.println("ERROR: Command too long; discarded");
            else {
                line[length] = '\0';
                serialCommand(line, now);
            }
            length = 0;
            overflow = false;
            return;
        }
        if (overflow) continue;
        if (ch < 32 && ch != '\t') {
            overflow = true;
        } else if (length + 1 < sizeof(line)) {
            line[length++] = ch;
        } else {
            overflow = true;
        }
    }
}

void setup() {
    // Preload the inactive level before enabling the output, including active-low drivers.
    gpio_set_level(static_cast<gpio_num_t>(LOCK_PIN), LOCK_ACTIVE_HIGH ? LOW : HIGH);
    pinMode(LOCK_PIN, OUTPUT);
    pinMode(PWM_LED_PIN, OUTPUT);
    analogWrite(PWM_LED_PIN, 0);
    pinMode(HEARTBEAT_PIN, OUTPUT);
    digitalWrite(HEARTBEAT_PIN, HEARTBEAT_ACTIVE_HIGH ? LOW : HIGH);
    Serial.begin(SERIAL_BAUD);
    savedSettings(settings, false);
    segment.duration = settings.segmentFadeMs;
    segment.profile = settings.segmentProfile;
    ambient.duration = settings.ambientFadeMs;
    ambient.profile = settings.ambientProfile;
    FastLED.addLeds<WS2812B, DATA_PIN, COLOR_ORDER>(leds, MAX_LED_STRIP_LENGTH);
    FastLED.setBrightness(255);
    FastLED.clear(true);

    uint32_t now = millis();
    button.begin(INPUT_PULLUP, now);
    door.begin(INPUT_PULLUP, now);
    latch.begin(INPUT_PULLUP, now);
    buttonArmed = !button.active; // A held button at boot must first be released.
    lastRefresh = lastHeartbeat = now;
    Serial.println("Started; unlock driver off");
    Serial.print("Door ");
    Serial.println(door.active ? "closed" : "open");
    Serial.println(latch.active ? "Latch closed" : "Latch opened");
    if (!latch.active) {
        state = settings.useDoor ? State::WAIT_DOOR : State::FULL;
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
    if (latchChanged) Serial.println(latch.active ? "Latch closed" : "Latch opened");

    if (state == State::IDLE && !latch.active) {
        state = settings.useDoor ? State::WAIT_DOOR : State::FULL;
        if (state == State::FULL) startFull(now);
        else setLightTargets(now);
    }
    if (state == State::WAIT_LATCH && !latch.active) {
        if (settings.useDoor) {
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
    } else if (state == State::WAIT_DOOR && (!settings.useDoor || !door.active)) {
        startFull(now);
    } else if (state == State::CLOSE_DELAY && !latch.active) {
        if (closeWasFull || !settings.useDoor || !door.active) startFull(now);
        else {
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

    handleSerial(now);
    now = millis();

    if (unlockDriving
        && uint32_t(now - unlockRequestedAt) >= settings.unlockTimeoutMs) {
        driveUnlock(false);
        Serial.println("ERROR: Latch did not open before unlock timeout; driver off");
        if (latch.active) {
            closeWasFull = false;
            state = State::CLOSE_DELAY;
            closedAt = now;
        }
    }

    if (state == State::CLOSE_DELAY
        && uint32_t(now - closedAt) >= settings.closeDelayMs) {
        lightsOff(now);
    }

    renderLights(now);
    if (uint32_t(now - lastHeartbeat) >= HEARTBEAT_HALF_PERIOD_MS) {
        lastHeartbeat = now;
        heartbeat = !heartbeat;
        digitalWrite(HEARTBEAT_PIN, (heartbeat == HEARTBEAT_ACTIVE_HIGH) ? HIGH : LOW);
    }
}
