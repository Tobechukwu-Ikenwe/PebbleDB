#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM

${CC:-cc} -std=c99 -Wall -Wextra -Wpedantic -Werror \
    -I"$root/include" -c "$root/src/pebbledb.c" -o "$work/pebbledb.o"
${CXX:-c++} -std=c++11 -Wall -Wextra -Wpedantic -Werror \
    -I"$root/tests/redboard_monitor_fake" \
    -I"$root/include" \
    -I"$root/examples/redboard_eeprom" \
    "$root/tests/redboard_monitor_fake/test.cpp" "$work/pebbledb.o" \
    -o "$work/test"
"$work/test" write "$work/eeprom.bin"
"$work/test" reopen "$work/eeprom.bin"
"$work/test" old "$work/eeprom.bin"
"$work/test" old8 "$work/eeprom.bin"
