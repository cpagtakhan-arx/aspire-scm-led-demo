# DoorLight

ESP32-C3 Super Mini, Arduino-ESP32 + FastLED. Keep both source files in
`DoorLight/`. Enable USB CDC on boot for USB serial at 115200 baud.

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
both full; segments use full brightness from the initial press. Door changes
only log.

Closed ambient target is 15; segments fade off. Segment brightness ceilings
fade using profile 2 (reverse traversal when decreasing). Abrupt blinking is
overlaid at 100%/80% of the fading ceiling, with a 1000 ms complete cycle;
`SEGMENT_FLASH_MS=0` disables it. Ambient never blinks.

Use 3.3 V sensors, suitable load drivers, flyback protection, common GND and
strip level shifting. Hardware must keep the driver inactive during reset.