# Contributing to PebbleDB

PebbleDB's core is C99 and uses caller-owned buffers and a page storage
interface. Keep device libraries out of `src/pebbledb.c`; put hardware code in
an adapter or application example. Changes to page format or recovery need
corresponding compatibility and interrupted-write tests.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j2
ctest --test-dir build --output-on-failure
```

The CTest suite includes the host database tests, a simulated flash device,
and a simulated RedBoard monitor. To run the monitor simulation alone:

```sh
sh tools/test_redboard_monitor_sim.sh
```

To compile the real Arduino sketches, install Arduino CLI and its `arduino:avr`
core, then run:

```sh
sh tools/stage_redboard_example.sh
sh tools/stage_redboard_monitor.sh
arduino-cli compile --fqbn arduino:avr:uno build/redboard_eeprom
arduino-cli compile --fqbn arduino:avr:uno build/redboard_monitor
```

The staged `build/` directory and local `*.pdb` files are ignored by Git.
Document physical results in
[`experiments/redboard/RESULTS.md`](experiments/redboard/RESULTS.md), including
the board, wiring, firmware revision, and actual output. Do not present host
simulation as a physical power-loss test. Do not commit personal sensor data
or large video captures by default.
