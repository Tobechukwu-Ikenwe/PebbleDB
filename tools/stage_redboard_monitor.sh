#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
destination="$root/build/redboard_monitor"
mkdir -p "$destination/pebbledb"
cp "$root/examples/redboard_monitor/redboard_monitor.ino" "$destination/"
cp "$root/examples/redboard_monitor/monitor.cpp" "$destination/"
cp "$root/examples/redboard_eeprom/eeprom_storage.h" "$destination/"
cp "$root/src/pebbledb.c" "$destination/"
cp "$root/include/pebbledb/pebbledb.h" "$destination/pebbledb/"
printf 'Staged Arduino monitor: %s\n' "$destination"
