# PebbleDB

PebbleDB is a C99 embedded database for increasing unsigned 64-bit keys. Its
core has no OS calls or heap allocation. It supports fixed or variable values,
durable append, binary-search lookup, inclusive range iteration, recovery, and
copy-on-write compaction. It includes Linux file storage and an adapter for
page-erasable NOR-style flash devices.

## Repository guide

| Area | Purpose |
|---|---|
| [`include/pebbledb`](include/pebbledb) and [`src`](src) | Portable core and storage adapters |
| [`examples`](examples) | Linux terminal demo and Arduino sketches |
| [RedBoard experiment](experiments/redboard/README.md) | Hands-on procedure, video script, and physical results |
| [RedBoard monitor guide](docs/REDBOARD_MONITOR.md) | Wiring, record format, capacity, and troubleshooting |
| [`tests`](tests) and [`sim`](sim) | Correctness and simulated device tests |
| [Contributing](CONTRIBUTING.md) | Build and testing instructions for changes |
| [Publishing](docs/PUBLISHING.md) | Export a clean Git tree for GitHub |

GitHub Actions runs the host tests and compiles both Arduino Uno sketches.
The [experiment results](experiments/redboard/RESULTS.md) distinguish host
simulation from checks still needed on physical hardware.

PebbleDB is available under the [MIT License](LICENSE).

## Build

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`build/pebbledb_bench` runs a separate durable-insert benchmark. The project
builds in CI on Ubuntu.

## Interactive terminal demo

The demo stores sensor readings in a Linux file. Start with an explicit new
file path:

```sh
cmake -S . -B build
cmake --build build
./build/pebbledb_demo --create sensor-readings.pdb
```

Choose `1` to insert a reading, then enter an increasing integer key, a
temperature in Celsius, and humidity in percent. For example, enter key `1`,
temperature `22.50`, humidity `45.25`; then key `2`, temperature `23.10`,
humidity `44.80`. Choose `3` to list records, `4` for the count, `5` to close
and reopen the same file, and `2` to retrieve a key after reopening. Choose
`6` to exit. To check persistence in a new process, run:

```sh
./build/pebbledb_demo --open sensor-readings.pdb
```

`--create` refuses to replace an existing file; `--open` requires an existing
database. The demo never erases a file on startup without `--create`. Its
records use fixed eight-byte values containing temperature and humidity in
hundredths. The file geometry is 512-byte pages and 202 pages, so the demo
must reopen its own files with the same executable settings.

## Simulated embedded device

Run `build/pebbledb_device_sim` to exercise the flash adapter against a
host-run NOR simulator. It models sixteen 256-byte erase sectors, enforces
one-way `1` to `0` programming, and treats the flash array as nonvolatile
across resets. The harness fills one bank, then interrupts the next insert at
each of 2,816 byte mutation points while that insert compacts into the other
bank. After every reset it reopens the database, checks all prior records and
the pending record's outcome, and retries the insert when needed. CTest runs
this harness automatically. The simulated device uses 512 bytes of page
buffers and a 112-byte `pdb_db` state on the tested 64-bit host; the flash
array is host memory standing in for nonvolatile storage.

The core and flash adapter also compile as freestanding Cortex-M3 objects with
`arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -ffreestanding -Os`. This checks
that the core has no POSIX dependency. It does not execute ARM instructions or
model peripheral timing; a board emulator and physical chip are still separate
validation targets.

## SparkFun RedBoard EEPROM trial

For the HC-SR04 distance monitor with a 16×2 LCD, timestamped DETECTED and
CRITICAL events, and `HISTORY` after reset, follow
[the RedBoard monitor guide](docs/REDBOARD_MONITOR.md). It is a separate Arduino
application and uses the same PebbleDB core and EEPROM page adapter.

For an ATmega328P RedBoard, the staged Arduino sketch uses the board's 1 KiB
EEPROM as a tiny PebbleDB store. It allocates two 128-byte page buffers and
stores two-byte ultrasonic distance readings in millimetres. Connect an
HC-SR04-compatible sensor with VCC to 5V, GND to GND, TRIG to D2, and ECHO to
D3. Disconnect USB power while wiring. The sketch does not erase EEPROM on
startup. Stage its source with:

```sh
sh tools/stage_redboard_example.sh
```

Open `build/redboard_eeprom/redboard_eeprom.ino` in Arduino IDE, select
**Arduino Uno** as the board, select the RedBoard's serial port, and upload.
Alternatively, with Arduino CLI and its AVR core installed:

```sh
arduino-cli compile --fqbn arduino:avr:uno build/redboard_eeprom
arduino-cli upload --fqbn arduino:avr:uno --port /dev/ttyUSB0 build/redboard_eeprom
arduino-cli monitor --port /dev/ttyUSB0 --config baudrate=115200
```

Replace `/dev/ttyUSB0` with the port your computer reports. Set the Serial
Monitor to **115200 baud**. Newline, carriage return, and no line ending are
accepted; send one command at a time. Point the sensor at a flat object about
10–100 cm away. Send `MEASURE` to check the live value without writing EEPROM.
Send `ADD` to save it, move the object, then send `ADD` again. `LIST` displays
the saved readings in millimetres; `COUNT` shows their number, and `READ <key>`
retrieves one. Send `REOPEN`, then `LIST` to check recovery. Reset the board
and send `LIST` again to verify the readings survived a restart.

If the board has no database yet, send `FORMAT` once to create one. **FORMAT
erases existing EEPROM records.** Older records made by the A0 demo are shown
as `old_adc` rather than distances; new records are marked as distance readings.
If `MEASURE` reports no echo, check power, TRIG/ECHO wiring, and the target
position; `ADD` will not save a failed measurement. The example has deliberately
small capacity and is intended for occasional measurements, not continuous
EEPROM logging. The LCD is not needed for this Serial Monitor test.

## API and memory

Provide a `pdb_storage`, an even `page_count` of at least six, and two
page-sized caller-owned RAM buffers in `pdb_config`. The storage and buffers
must remain valid for the lifetime of the database. `pdb_open(..., 1)` erases
the configured storage region and creates a new database. `pdb_open(..., 0)`
recovers the existing one. Use `pdb_put`, `pdb_get`, `pdb_iter_range`,
`pdb_iter_next`, and `pdb_close`. `pdb_compact` may be called explicitly; puts
invoke it automatically when the active bank is full.

The engine needs `sizeof(pdb_db) + 2 * page_size` bytes of RAM, plus caller
output and adapter state. The Linux adapter uses a 256-byte stack buffer for
erasing. There is no allocation during operations. Values may be zero length
in variable mode. The maximum value length is `page_size - 38`. Setting
`fixed_value_size` to a nonzero value enforces that exact length. Inputs and
outputs must not overlap the internal page buffers.

Keys must increase strictly. No update or delete operation exists. Reads and
iterators do not modify data. An iterator captures the current data-page end;
a compaction invalidates it. The engine assumes one writer and serialized
access to its storage region. Separate instances require separate buffers.

## Storage layout and lookup

Storage is split into two equal banks. Each bank starts with a header containing
the format version, geometry, value mode, generation, and checksum. Data pages
hold one or more sorted entries of `(key: u64, length: u16, value: bytes)`.
Their 24-byte header contains a page number, first key, entry count, used
length, and checksum. A four-byte checksum complement ends each page. Integers
are little-endian; unused bytes are `0xff`. The format version is 2 and is
incompatible with the earlier one-record-per-page prototype.

Each put writes and flushes a new immutable page. When a bank fills, compaction
copies its live records into packed pages in the other bank. It flushes those
pages before publishing the new bank header. The old bank remains readable
until the next compaction reuses it. Lookup binary-searches data pages by their
last key, then searches the selected page. The page sequence is the index, so
recovery rebuilds count and last key by scanning the active bank. Open costs
O(page_count) reads; lookup costs O(log data_pages) page reads plus one page
scan. A normal put costs one page write and flush. Compaction costs a scan of
the active bank and writes for its packed output.

The packed format fits more small records than one-record pages. Capacity is
still finite: each bank has `page_count / 2 - 1` data pages. When its records
cannot be packed further, `pdb_put` returns `PDB_FULL`. Full-size values use
one page each. Recreating the database erases old data.

## Storage and recovery contract

All callbacks operate on exact page-sized buffers and return zero on success.
`erase` sets one page to `0xff`; `write` writes a full erased page; `flush`
makes preceding writes and erases durable. The core checks page headers,
entries, padding, checksum, and footer. These checks detect accidental damage
and typical torn writes; they are not cryptographic protection.

On reopen, the highest valid bank generation is selected. An incomplete final
append is discarded and its page erased if subsequent pages are blank. Damage
to an earlier committed page or unexpected later data returns `PDB_CORRUPT`.
If a write or flush fails, `pdb_put` or `pdb_compact` returns `PDB_UNCERTAIN`
and blocks further writes until reopen. The pending operation may or may not
have committed. Check its key after reopening before retrying. The recovery
guarantee depends on the storage provider honoring flush ordering.

The Linux adapter uses `pread`, `pwrite`, and `fsync`; an existing file must
have exactly `page_size * page_count` bytes. The flash adapter delegates to
caller-supplied read, whole-page program, sector erase, and sync functions.
**Its sector erase size must equal the PebbleDB page size**, and the selected
region must be aligned and reserved for this database. The adapter programs
each erased sector once and never assumes byte rewriting. The fake NOR test
enforces bit transitions and injects an interrupted bank-header program. No
specific physical flash chip or board has been tested.

## EmbedDB reference

EmbedDB's [core header](https://github.com/ubco-db/EmbedDB/blob/main/src/embedDB/embedDB.h)
defines configurable state, a function-pointer file interface, separate page
buffers, variable data, and consistency flags. Its [initializer](https://github.com/ubco-db/EmbedDB/blob/main/src/embedDB/embedDB.c)
calculates records per page and configures spline or binary search. Its
[recovery tests](https://github.com/ubco-db/EmbedDB/blob/main/test/test_embedDB_data_recovery/test_embedDB_data_recovery.cpp)
reopen file-backed storage. Its [record-consistency tests](https://github.com/ubco-db/EmbedDB/blob/main/test/test_record_level_consistency/test_record_level_consistency.cpp)
exercise temporary pages and page boundaries. PebbleDB uses the same testing
discipline and explicit storage contract, while implementing its own two-bank
copy-on-write layout instead of EmbedDB's spline or circular data layout.
