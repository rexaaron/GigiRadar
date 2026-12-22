#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p .tools/webdeps
if [ ! -x .tools/emsdk/emsdk ]; then
    git clone --depth 1 https://github.com/emscripten-core/emsdk.git .tools/emsdk
fi
(
    cd .tools/emsdk
    ./emsdk install 7.0.5
    ./emsdk activate 7.0.5
)
curl -fsSL --retry 2 https://github.com/bblanchon/ArduinoJson/releases/download/v7.4.3/ArduinoJson-v7.4.3.h -o .tools/webdeps/ArduinoJson.h
echo 'ab5fbb8268b846b5f4bc5a5fee11bb2c96f7b8b846f5bef6540afb6a9cc76a5b  .tools/webdeps/ArduinoJson.h' | shasum -a 256 -c -
