# DoorLight

ESP32-C3 Super Mini, Arduino-ESP32 + FastLED. Keep both source files in
`DoorLight/`. Enable USB CDC on boot for serial debugging at 115200 baud.

| GPIO | Function |
|---|---|
| 4 | Button to GND, internal pull-up |
| 1 | WS2812B data; 33 LEDs in segments 4/8/14/7 |
| 0 | Ambient MOSFET PWM, 8-bit |
| 5 | Latch input, pull-up; LOW = closed by default |
| 6 | Door input, pull-up; LOW = closed by default, debug only |
| 7 | HIGH until latch opens, maximum `UNLOCK_TIMEOUT_MS` (10 seconds) |
| 8 | Active-low heartbeat, 2 Hz (typical Super Mini) |

Press: select a segment if none is active; if the latch is closed, request
unlocking and dim ambient. Latch opening stops the driver and brightens ambient.
Latch closure mechanically locks immediately; after 1 second both lights start
fading off. Reopening cancels that delay. Door changes only produce serial logs.
Repeated presses do not restart an active cycle. A boot-held button needs release.

Both sensors have internal pull-ups. `LATCH_CLOSED_HIGH` and `DOOR_CLOSED_HIGH`
default to false: LOW = closed, HIGH = open. Flip either for the opposite sensor.
Heartbeat polarity is independently configurable. Unlock timeout stops the
driver and logs an error once; lighting and latch monitoring continue unchanged.
After a timeout, a fresh button press retries without changing the segment.
Holds do not cancel requests. Use a driver/load rated for the configured on-time,
3.3 V sensor logic, common GND, flyback
protection and strip level shifting. Hardware must keep the driver inactive
during reset/power-up.

Both fade defaults select profile 2 (the supplied quartic table). Increasing
fades traverse it forward; decreasing fades traverse it backward, mapped across
the full current-to-target brightness range. Fractional brightness is retained
until final PWM/RGB rounding. Both off fades start together but have independent
durations. At 80 ms and 20 ms refresh, a segment fade has about four updates;
lengthen `DEFAULT_SEGMENT_FADE_MS` for a more visible curve. Physical output is
8-bit, so small brightness ranges cannot display all 75 distinct samples.