# aspire-scm-led-demo

# Demo

* Press the button
  * Ambient light goes to dim 
  * Segment is highlighted
* Open the door
  * Ambient light goes to full brightness
* (Grab your items)
* Close the door
  * All lights fade off

# Projects

| project/binary       | description |
|----------------------|-------------|
| scm-led-demo		   | Demo program with door sensor |
| scm-led-demo-no-door | Demo program with **no** door sensor. Uses the latch sensor to detect door state and assumes no foul play (Someone closing the latch without the door closed). Use this program if you have inconsistent magnet readings from the door. |
| scm-led-demo-


# Board Setup
MCU is an ESP32-C3 SuperMini

| pin | description  |
|-----|--------------|
| 0   | Ambient PWM  |
| 1   | P2L Data     | 
| 4   | Button       | 
| 5   | Latch Sensor |
| 6   | Door Sensor  |
| 7   | Lock Signal  |