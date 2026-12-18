# PebbleDB RedBoard demo: video script

Target length: about 3–4 minutes. Film actual hardware and Serial Monitor
output. Keep one continuous shot through the reset and recovery proof if
possible. Read the values that appear on your board; the example distances
below are target positions, not claimed test results.

## Before recording

1. Connect HC-SR04 VCC→5V, GND→GND, TRIG→D2, ECHO→D3. Keep the 16×2 LCD on
   RS→D13, E→D12, D4→D11, D5→D10, D6→D9, D7→D8, with LCD power, RW→GND,
   and VO connected to the potentiometer's middle pin. Unplug USB while
   changing wires.
2. Stage and upload `build/redboard_monitor/redboard_monitor.ino` using
   `sh tools/stage_redboard_monitor.sh`. Select **Arduino Uno** in Arduino IDE.
   Set Serial Monitor to **115200 baud**. Confirm the startup banner says
   `PebbleDB RedBoard proximity monitor` and that the LCD shows text.
3. Check the startup saved count. The EEPROM can hold 17 total two-byte
   records or 11 total eight-byte records. If it is full, capture the existing
   history first; erase only if you intentionally choose to start a new run.
4. Put a flat target on a ruler or tape measure so 30 cm and 10–15 cm are easy
   to show on camera. Move it beyond 60 cm for at least five seconds before
   the first alert. Frame the RedBoard, sensor, LCD, target, and Serial Monitor.

## Shot-by-shot actions and narration

| Time | Show and do | Say |
|---|---|---|
| 0:00–0:20 | Close shot of RedBoard, HC-SR04, LCD, and USB. Point to the sensor and the LCD. | “This is PebbleDB running on a SparkFun RedBoard. The ultrasonic sensor measures distance, the LCD shows the live state, and PebbleDB stores alert events in the board’s EEPROM.” |
| 0:20–0:40 | Show the Serial Monitor startup banner and the LCD. If you reset for this shot, leave the target beyond 60 cm. | “The application starts on its own. It opens the database already in EEPROM and prints its saved history. I do not have to type a command to begin measuring.” |
| 0:40–1:00 | Hold the target beyond 60 cm for about five seconds. Show CLEAR on the LCD and the saved count. | “Above 50 centimetres, the state is CLEAR. CLEAR makes no database record. Holding it beyond 60 centimetres also rearms the next alert.” |
| 1:00–1:35 | Move the target to about 30 cm and hold for two seconds. Focus on `DETECTED` on the LCD and the `STATE DETECTED` / `SAVED` lines in Serial Monitor. Pause so the key and uptime are legible. | “Between 20 and 50 centimetres, the confirmed state is DETECTED. PebbleDB saves one event with a strictly increasing key, elapsed milliseconds since boot, the measured distance, and the state.” |
| 1:35–2:05 | Move the target to about 10–15 cm and hold for two seconds. Show CRITICAL and its new `SAVED` line. Keep the target still for a few more seconds. | “At 20 centimetres or closer, the state is CRITICAL. A new event is saved. Holding the object still does not fill EEPROM with duplicates.” |
| 2:05–2:25 | Keep the pre-reset `SAVED` lines visible. Read or point to their keys and the saved count. | “These events are in EEPROM, not just in RAM. I’ll reset the board and check the same records.” |
| 2:25–2:55 | Press the RedBoard Reset button on camera. Show the startup banner, reopened count, and automatically printed history. Pause beside the earlier keys if the framing permits. | “Reset clears the program’s RAM. PebbleDB reopens EEPROM, rebuilds its state, and prints the committed records. The earlier keys and measurements are still here.” |
| 2:55–3:15 | Show the LCD live again and the source tree or repository README. | “The sensor and LCD code belongs to this Arduino application. PebbleDB’s core uses a page storage interface; this board supplies an EEPROM adapter. The same core can use a Linux file adapter in the host tests.” |

## On-screen labels

Use short labels only where the camera needs help: `CLEAR > 50 cm`,
`DETECTED 20–50 cm`, `CRITICAL ≤ 20 cm`, and `EEPROM records survive reset`.
The saved `uptime_ms` is elapsed time since boot. Do not label it as a date or
clock time. Show actual `SAVED` and recovered `HISTORY` lines from the board;
do not replace them with invented values.

If the LCD is blank, fix its power, contrast, and pin wiring before recording
the LCD shots. A four-pin I²C LCD needs a different display driver than the
parallel `LiquidCrystal` constructor used here. If a sensor echo is missing,
the LCD shows `NO ECHO` and no event is written; reposition the target and
repeat the shot.
