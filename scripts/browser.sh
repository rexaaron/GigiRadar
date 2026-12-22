#!/bin/bash
set -e
cd "$(dirname "$0")/.."
source .tools/emsdk/emsdk_env.sh >/dev/null 2>&1
mkdir -p .tools/web
em++ -std=c++17 -O2 -pthread -sPTHREAD_POOL_SIZE=3 -sINITIAL_MEMORY=67108864 \
    -sEXPORTED_RUNTIME_METHODS=HEAPU16,UTF8ToString \
    -DLODEPNG_NO_COMPILE_ENCODER -DLODEPNG_NO_COMPILE_DISK -DLODEPNG_NO_COMPILE_CPP \
    -DLODEPNG_MAX_ALLOC=524288 -I.tools/webdeps -I.pio/libdeps/freenove/ArduinoJson/src -Ilib/lodepng \
    src/main.cpp lib/lodepng/lodepng.cpp -o .tools/web/firmware.js
