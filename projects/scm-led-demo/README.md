# DoorLight

ESP32-C3 Super Mini, Arduino-ESP32 + FastLED. Keep both source files in
`DoorLight/`. Enable USB CDC on boot for USB serial at 115200 baud.

## Serial configuration

Send one command per line (LF or CRLF) through the serial monitor. Names and
commands are case-sensitive. `SET` changes RAM immediately; only `SAVE CONFIG`
writes ESP32 Preferences flash. Saved settings load automatically at boot.
With no saved settings, use the defaults below from `config.h`. Invalid saved
settings or storage failures print an error; startup retains the defaults.

```text
GET ALL
GET AMBIENT_PWM_CLOSED
SET AMBIENT_PWM_CLOSED 18
SET SEG_COLOR #FF8000
SET SEGMENT_FLASH_MS 0
SAVE CONFIG
LOAD DEFAULTS
```

`GET ALL` lists every exposed RAM value. `LOAD DEFAULTS` applies `config.h`
defaults without saving: reboot still loads the previously saved settings.
To make defaults persistent, send `LOAD DEFAULTS`, then `SAVE CONFIG`.
Repeated saves wear flash; save only when satisfied with the settings.

| Property | Description | Valid range/format | Default |
|---|---|---|---|
| `SEG_COLOR` | Selected segment RGB colour | `#RRGGBB` or `0xRRGGBB` | `#0040FF` |
| `AMBIENT_PWM_CLOSED` | Idle ambient brightness | 0-255, not above open | 15 |
| `AMBIENT_PWM_DIM` | Ambient brightness awaiting opening | 0-255, not above open | 20 |
| `AMBIENT_PWM_OPEN` | Full ambient brightness | 0-255, at least dim and closed | 120 |
| `SEGMENT_PWM_DIM` | Dim segment brightness, door mode | 0-255, not above open | 5 |
| `SEGMENT_PWM_OPEN` | Full segment brightness | 0-255, at least dim | 20 |
| `SEGMENT_BLINK_LOW_PERCENT` | Low phase percentage of fading ceiling | 0-100 | 80 |
| `SEGMENT_FLASH_MS` | Complete high/low blink cycle, ms | 0 disables; 2-2147483647 | 1000 |
| `USE_DOOR_SENSOR` | Door required for full lighting | `true`/`false` or 1/0 | `true` |
| `SEGMENT_FADE_MS` | Segment brightness transition duration, ms | 0-2147483647; 0 = instant | 1500 |
| `AMBIENT_FADE_MS` | Ambient transition duration, ms | 0-2147483647; 0 = instant | 1500 |
| `UNLOCK_TIMEOUT_MS` | Maximum continuous unlock drive, ms | 1-2147483647 | 10000 |
| `CLOSE_LIGHTS_OFF_DELAY` | Delay before closed lighting, ms | 0-2147483647 | 600 |
| `SEGMENT_FADE_PROFILE` | Segment curve index | 0 = linear, 1 = ease-in-out, 2 = quartic | 2 |
| `AMBIENT_FADE_PROFILE` | Ambient curve index | 0 = linear, 1 = ease-in-out, 2 = quartic | 2 |

Brightness and time values are decimal integers; signs, fractions, trailing
text and unknown properties are rejected without changing any setting.
Commands must be at most 95 characters. Pins, polarities, segment lengths,
debounce, heartbeat and the profile tables are not exposed.

### Walkthrough

Start with `GET ALL`. Adjust colour/brightness, check the physical result, then
save. For example, lower the ambient maximum to 10 by lowering its dependent
values first:

```text
SET AMBIENT_PWM_CLOSED 5
SET AMBIENT_PWM_DIM 8
SET AMBIENT_PWM_OPEN 10
GET AMBIENT_PWM_OPEN
SAVE CONFIG
```

For steady segments, send `SET SEGMENT_FLASH_MS 0`; to restore blinking:

```text
SET SEGMENT_BLINK_LOW_PERCENT 80
SET SEGMENT_FLASH_MS 1000
SET SEGMENT_FADE_PROFILE 2
SET SEGMENT_FADE_MS 1500
```

Changing a brightness target preserves the current fade value. Changing a
fade duration/profile restarts the remaining transition from the current value.
Colour and blink percentage change at the next output refresh; a changed blink
period starts a new high phase. Ambient never blinks. Shortening an elapsed
unlock timeout or close delay takes effect in the current loop without resetting
its timer. Disabling the door sensor while awaiting the door promotes an open
latch to full lighting; an already-full cycle remains full until latch closure,
even if the door sensor is subsequently enabled.

## Operation

| GPIO | Function |
|---|---|
| 4 | Button to GND, internal pull-up |
| 1 | WS2812B data; segments 4/8/14/7 |
| 0 | Ambient MOSFET PWM |
| 5 | Latch input, pull-up |
| 6 | Door input, pull-up |
| 7 | Unlock request, HIGH until latch opens or 10-second timeout |
| 8 | Active-low 2 Hz heartbeat (typical Super Mini) |

Sensor defaults: HIGH = closed, LOW = open; configurable independently.
Every fresh button press requests unlocking regardless of lighting state.
An already-open latch immediately stops the request; repeated presses cannot
extend continuous driver on-time. Select a segment only if none is active.
A boot-held button needs release. Timeout stops the driver, logs once and
starts the return-to-closed delay if the latch is still closed.

`USE_DOOR_SENSOR=true`: button immediately dims both lights; latch opening
stops the driver, door opening makes both full only while the latch is open.
Latch closure always starts the 600 ms return-to-closed delay, even after a
brief release without door opening. A closed latch overrides an open door
reading. Latch reopening cancels the delay. `false`: latch opening alone makes
both full; segments use full brightness
from the initial press. Door changes only log.

Closed ambient target is 15; segments fade off. Segment brightness ceilings
fade using profile 2 (reverse traversal when decreasing). Abrupt blinking is
overlaid at 100%/80% of the fading ceiling, with a 1000 ms complete cycle;
`SEGMENT_FLASH_MS=0` disables it. Ambient never blinks.

Use 3.3 V sensors, suitable load drivers, flyback protection, common GND and
strip level shifting. Hardware must keep the driver inactive during reset.