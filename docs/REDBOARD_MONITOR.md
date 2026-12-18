# RedBoard proximity monitor

This Arduino application measures distance with an HC-SR04 sensor, shows the
filtered measurement and proximity state on a 16×2 LCD, and saves a timestamped
event when the confirmed state enters DETECTED or CRITICAL. CLEAR does not
create a record; it rearms the next alert. Events use the RedBoard's onboard
EEPROM through PebbleDB. It starts automatically when powered on; no Serial
command is needed. At startup it prints the existing history. A reset clears
RAM, then the application opens the same EEPROM database and prints the saved
events again.

PebbleDB's core, public API, page format, recovery, and compaction code are
unchanged. The application uses `pdb_open`, `pdb_put`, `pdb_get`,
`pdb_iter_range`, `pdb_iter_next`, `pdb_count`, and `pdb_close`. The two RedBoard
examples share the same EEPROM page callbacks.

## Hardware and wiring

Required: SparkFun RedBoard compatible with Arduino Uno/ATmega328P, HC-SR04
ultrasonic sensor, parallel 16×2 LCD, USB cable, and wiring. Disconnect USB
power while changing connections.

| Device pin | RedBoard pin |
|---|---|
| HC-SR04 VCC | 5V |
| HC-SR04 TRIG | D2 |
| HC-SR04 ECHO | D3 |
| HC-SR04 GND | GND |
| LCD RS | D13 |
| LCD E | D12 |
| LCD D4 | D11 |
| LCD D5 | D10 |
| LCD D6 | D9 |
| LCD D7 | D8 |
| LCD VSS | GND |
| LCD VDD | 5V |
| LCD RW | GND |
| LCD VO (pin 3) | Potentiometer middle pin (wiper) |

The application uses exactly `LiquidCrystal lcd(13, 12, 11, 10, 9, 8)`.
Connect the potentiometer's two outer pins to 5V and GND. If its middle pin
is still connected to A0 from the earlier trial, move it to LCD VO; this
monitor does not use A0. Keep the LCD's existing backlight wiring. If the
backlight is on but the characters are invisible, turn the contrast knob.

## Build and upload

From the repository root:

```sh
sh tools/stage_redboard_monitor.sh
```

Open `build/redboard_monitor/redboard_monitor.ino` in Arduino IDE. Select
**Arduino Uno**, select the RedBoard's USB serial port, and click **Upload**.
Arduino IDE includes the `LiquidCrystal` and `EEPROM` libraries used here.
Serial Monitor at **115200 baud** is optional for watching events and history.
The sketch accepts newline, carriage return, or no line ending for optional
commands.

With an installed `arduino-cli` and AVR core, the equivalent commands are:

```sh
arduino-cli compile --fqbn arduino:avr:uno build/redboard_monitor
arduino-cli upload --fqbn arduino:avr:uno --port /dev/ttyUSB0 build/redboard_monitor
arduino-cli monitor --port /dev/ttyUSB0 --config baudrate=115200
```

Replace `/dev/ttyUSB0` with the actual port. Uploading the sketch does not
erase EEPROM. On startup it opens an existing two-byte or eight-byte PebbleDB
database. If and only if all 1,024 EEPROM bytes are blank, it creates a new
two-byte database automatically. Nonblank data that cannot be opened is left
untouched and logging stops with an error.

## What the monitor does

Every 250 ms the application sends a 10 μs pulse on D2 and times ECHO on D3.
`pulseIn` has a 30 ms timeout. A missing pulse or a calculated distance outside
2–400 cm is invalid; it is shown as `NO ECHO` and is never stored. The last
three valid measurements are median-filtered. A new proximity state must be
seen on three filtered measurements before it is accepted. These settings are
application constants near the top of `monitor.cpp`.

| Filtered distance | State |
|---|---|
| Above 50 cm | CLEAR |
| Above 20 cm through 50 cm | DETECTED |
| 20 cm or less | CRITICAL |

The LCD shows `PebbleDB monitor` for two seconds at startup, then its first row
shows the filtered distance in centimetres. Its second row
shows the confirmed state and saved record count. Both rows are overwritten
completely on update, so shorter text leaves no old characters behind. Serial
Monitor prints confirmed DETECTED/CRITICAL state changes, saved events, and
errors; `STATUS` reports the current reading, state, and count on demand.

The application writes one record when a confirmed state changes to DETECTED
or CRITICAL. Holding an object at the same distance makes no additional
writes. CLEAR makes no record. To rearm after an alert, the filtered distance
must stay at least 60 cm for three seconds after CLEAR is confirmed. This
prevents brief false long echoes from creating repeated alerts. Missing echoes
neither create records nor rearm an alert, and they do not print repeated
Serial messages. On reopen, the last saved state is
restored so a reset does not duplicate an active alert. New two-byte records
pack distance and state into the value and place the elapsed `millis()` in the
low 32 bits of the strictly increasing PebbleDB key. The high 32 bits form a
boot epoch that increases on restart or timer wrap. `HISTORY` prints these
keys as `<epoch>:<uptime_ms>`. The timestamp is elapsed time since **that
boot**, not calendar time. An external real-time clock would be needed for
dates.

The new two-byte value uses the top nibble `0xC` for DETECTED or `0xD` for
CRITICAL and its lower 12 bits for distance in millimetres (2–400 cm). The
older two-byte A0 and distance records have different tags, so `HISTORY`
labels them as old readings without inventing timestamps. A previously created
eight-byte monitoring database also remains usable; new events in that format
use its existing sequential key and this value layout:

| Byte | Meaning |
|---|---|
| 0 | Application tag `0xA1` |
| 1 | State: 0 CLEAR, 1 DETECTED, 2 CRITICAL |
| 2–3 | Distance in millimetres, little-endian (0.1 cm units) |
| 4–7 | Elapsed `millis()` timestamp, little-endian |

PebbleDB stores the key and value length alongside either value. `HISTORY`
uses the public iterator; `READ <key>` or `READ <epoch>:<uptime_ms>` uses
`pdb_get`.

## EEPROM capacity and lifetime

The existing configuration reserves the entire 1,024-byte EEPROM as eight
128-byte pages. PebbleDB splits it into two four-page banks. Each bank has one
metadata page and three data pages. A data page spends 24 bytes on its header
and four bytes on its footer, leaving 100 bytes for entries. Each monitoring
entry needs 8 bytes for its key and 2 for its length. With a two-byte value,
it takes 12 bytes and a compacted page holds eight entries. With an eight-byte
value, it takes 18 bytes and a compacted page holds five. Normal `pdb_put`
writes a new immutable page and needs room for one after compaction. The tested
maximum is **17 total records in two-byte mode** or **11 in eight-byte mode**.
The next put returns `PDB_FULL`; the application stops before retrying a full
store. There is **no fixed run duration**: capacity is consumed only by new
DETECTED/CRITICAL events. The earlier two records on the board count toward
the two-byte limit, leaving room for up to 15 new events.

EEPROM has finite write endurance. This is a short demonstration, not a
continuous or unattended logger. The program never cycles or erases old data
automatically when EEPROM contains a database. `FORMAT YES` remains available
as an explicit destructive reset; it creates a new two-byte database. The old
two-byte records and previous eight-byte monitoring records are preserved and
read automatically without formatting. Older CLEAR records from the previous
monitor remain in `HISTORY`; the updated sketch creates no new CLEAR records.

## Serial commands

| Command | Result |
|---|---|
| `STATUS` | Sensor, state, database availability, saved count, logging status |
| `HISTORY` | Every saved measurement and total count |
| `READ 1` or `READ 1:12345` | One old or new record by its printed key |
| `REOPEN` | Close and recover the same EEPROM database |
| `LCDTEST` | Show a fixed two-line LCD pattern for three seconds |
| `FORMAT YES` | **Erase** EEPROM records and create a new two-byte database |
| `HELP` | List commands |

No commands are required for measurement, logging, startup recovery, or the
startup history printout. Commands work while periodic measurements continue.
A failed database write
prints its PebbleDB status and pauses logging; `REOPEN` lets you inspect which
records actually committed. A missing echo never triggers a write.

## If the LCD is blank

First confirm the updated sketch actually uploaded. After reset, Serial Monitor
at 115200 baud must print `PebbleDB RedBoard proximity monitor`. The older
`distance logger` message means the earlier sketch is still on the board.
The LCD should show `PebbleDB monitor` for two seconds on startup.
Send `LCDTEST`: Serial Monitor should say the test was shown, and the LCD should
show `LCD TEST 1234567` and `ROW 2 WORKS` for three seconds. This test does not
depend on sensor readings or a working database.

If Serial Monitor confirms `LCDTEST` but the LCD remains blank, check the LCD's
VSS/GND and VDD/5V, RS/D13, E/D12, D4–D7/D11–D8, and RW/GND connections.
Adjust the contrast potentiometer connected to VO slowly through its range;
text can be invisible when contrast is set incorrectly. This sketch's
`LiquidCrystal(13,12,11,10,9,8)` constructor is for a **parallel** LCD. A
four-pin I²C backpack needs different display code and wiring.

## Demonstration

1. Upload the new monitor sketch and power the board. It opens the existing
   database automatically, or creates one if EEPROM is entirely blank.
2. Watch the LCD startup message, then point the sensor at a flat object
   farther than 50 cm; the LCD should show CLEAR without saving a new record.
3. Move the object to 20–50 cm and hold it for about two seconds. The LCD
   should show DETECTED and Serial Monitor should print one `SAVED key=...`
   event with an uptime timestamp. Move it to 20 cm or closer and hold it to
   get one CRITICAL event. Holding it still creates no further records.
4. `HISTORY` is printed at startup. You can send `HISTORY` again to inspect
   records after moving the object. Move the object beyond 60 cm and hold it
   there for about five seconds to rearm; CLEAR saves no record.
5. Press the RedBoard Reset button. The startup message and history should
   show previously committed records automatically. The LCD count should
   match. The LCD continues measuring after storage reaches its limit.

## Verification and limits

The monitor and original EEPROM demo compiled for `arduino:avr:uno`. The monitor
used 18,750 bytes of flash and 783 bytes of global RAM in the tested build.
Both existing host PebbleDB tests passed. Host-side capacity runs saved 17
two-byte records or 11 eight-byte records before `PDB_FULL`, then reopened
with the expected count. An
application simulation verified that CLEAR created no record; DETECTED and
CRITICAL transitions each created one; holding an alert state or losing an echo
created no duplicates; a brief CLEAR did not rearm; LCDTEST displayed its
pattern; logging stopped at 17
records without overwriting; and reopen automatically printed all 17. It also
checked that older two-byte and eight-byte databases open without erasure and
can be extended. Run it directly with
`sh tools/test_redboard_monitor_sim.sh`; it is also included in CTest when a
C++ compiler is available. Physical LCD, sensor, upload, and reset behaviour
must be checked on the connected RedBoard; host compilation and simulation
cannot verify wiring.
