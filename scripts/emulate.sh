#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
build=.pio/build/qemu
.venv/bin/python -m esptool --chip esp32s3 merge_bin -o "$build/flash.bin" --fill-flash-size 4MB \
  0x0 "$build/bootloader.bin" 0x8000 "$build/partitions.bin" \
  0xe000 "$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin" \
  0x10000 "$build/firmware.bin"
export DYLD_LIBRARY_PATH="$PWD/.tools/lib"
exec .tools/qemu/bin/qemu-system-xtensa -M esp32s3 -nographic -no-reboot \
  -drive file="$build/flash.bin",if=mtd,format=raw
