# RedBoard experiment results

This file separates host verification from observations on the user's board.
Update it with photos, serial output, and reset observations after each
hardware run. Do not describe an unperformed check as passed.

## Host checks

- The current monitor and the original EEPROM sketch compiled for
  `arduino:avr:uno` on the development machine.
- `ctest --test-dir build --output-on-failure` passed all three tests:
  PebbleDB correctness, simulated flash device, and RedBoard monitor
  simulation.
- The application simulation verified event-only writes, no duplicate after
  missing echoes or brief CLEAR readings, old EEPROM format reopen, full
  capacity handling, and recovery after a simulated restart.

## Physical observations supplied during development

- The RedBoard printed `SAVED` lines for CRITICAL distances between about
  2.7 and 8.6 cm. The count reached at least seven.
- The earlier firmware printed intermittent missing-echo messages and repeated
  CRITICAL saves. The current firmware suppresses those messages and requires
  a sustained clear reading before rearming; this change still needs a new
  physical run to confirm its effect.
- LCD text and the final reset/recovery sequence have not been independently
  verified in this workspace. The board's USB serial device was unavailable
  to the development environment.

## Record the next run

| Check | Observation |
|---|---|
| LCD startup text visible | Pending |
| DETECTED at roughly 30 cm | Pending |
| CRITICAL at roughly 10–15 cm | Pending |
| Saved keys before reset | Pending |
| Same keys printed automatically after reset | Pending |
| Saved count before and after reset | Pending |
| LCD pin count and contrast wiring | Pending |

Keep raw serial captures and any photos in a local `captures/` directory.
Large video files and personal device data should stay out of the GitHub
repository unless you deliberately choose to publish them.
