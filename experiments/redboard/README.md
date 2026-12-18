# RedBoard distance experiment

This is the practical hardware demonstration of PebbleDB on a SparkFun
RedBoard/Arduino Uno. The HC-SR04 supplies distance measurements, the 16×2
parallel LCD shows the filtered distance and state, and PebbleDB stores
DETECTED and CRITICAL events in the board's 1 KB EEPROM. The application
starts measuring and opens existing records when powered on. CLEAR produces
no new record.

- [Wiring, build, data format, and capacity](../../docs/REDBOARD_MONITOR.md)
- [Video presentation script](VIDEO_SCRIPT.md)
- [Experiment results and remaining physical checks](RESULTS.md)
- [Application source](../../examples/redboard_monitor/monitor.cpp)

## Run the experiment

1. Wire HC-SR04 VCC to 5V, GND to GND, TRIG to D2, and ECHO to D3. Keep the
   LCD's `LiquidCrystal(13, 12, 11, 10, 9, 8)` wiring; connect LCD VO to the
   potentiometer wiper for contrast.
2. From the repository root, run `sh tools/stage_redboard_monitor.sh`. Open
   `build/redboard_monitor/redboard_monitor.ino` in Arduino IDE, select
   **Arduino Uno** and the RedBoard's port, then upload.
3. Move a flat target beyond 60 cm and hold it there for about five seconds.
   This rearms the monitor without writing a record.
4. Hold the target at about 30 cm for two seconds to get DETECTED. Hold it at
   10–15 cm for two seconds to get CRITICAL. The LCD shows the current state;
   Serial Monitor at 115200 baud shows saved events.
5. Press Reset with the board still powered. PebbleDB reopens EEPROM and
   prints the saved history automatically. Compare keys and saved count with
   the pre-reset output. No Serial command is required.

The thresholds are: CLEAR above 50 cm; DETECTED above 20 cm through 50 cm;
CRITICAL at 20 cm or less. Another alert is rearmed only after a confirmed
reading of at least 60 cm is held for three seconds. Event timestamps are
elapsed milliseconds since the current boot, not calendar time.

The application never erases a nonblank EEPROM automatically. `FORMAT YES`
is an optional destructive command for an intentional reset. Record capacity
is 17 total in the two-byte mode used by the earlier EEPROM sketch, or 11
total when continuing a previous eight-byte monitor database.
