#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
python3 -m venv .venv
.venv/bin/python -m pip install platformio==6.2.0 esptool==4.14.0 'cryptography>=41' Pillow==11.3.0
.venv/bin/pio pkg install
mkdir -p .tools
(
  cd .tools
  if [ ! -f qemu.tar.xz ]; then
    curl -fsSL --retry 2 https://github.com/espressif/qemu/releases/download/esp-develop-9.2.2-20260417/qemu-xtensa-softmmu-esp_develop_9.2.2_20260417-aarch64-apple-darwin.tar.xz -o qemu.tar.xz
  fi
  echo 'bb8c15810565d3df1665dc34962430885e11bc95575b228fb44698146be1e9d6  qemu.tar.xz' | shasum -a 256 -c -
  tar xf qemu.tar.xz
)
python3 scripts/libs.py
