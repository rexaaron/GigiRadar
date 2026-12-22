PIO := .venv/bin/pio
.PHONY: build setup emulate test upload monitor virtual
build:
	$(PIO) run -e freenove
setup:
	./scripts/setup.sh
virtual:
	$(PIO) run -e qemu
emulate: virtual
	./scripts/emulate.sh
test: build virtual
	.venv/bin/python scripts/smoke.py
upload:
	$(PIO) run -e freenove -t upload $(if $(PORT),--upload-port $(PORT))
monitor:
	$(PIO) device monitor -b 115200 $(if $(PORT),-p $(PORT))

.PHONY: simulator browser
simulator: browser
	.venv/bin/python simulator/web.py
browser: .tools/web/firmware.js
.tools/web/firmware.js: src/main.cpp $(wildcard src/*.h simulator/*.h) scripts/browser.sh lib/lodepng/lodepng.cpp lib/stb/stb_image.h
	./scripts/browser.sh

.tools/frame: simulator/frame.cpp src/radar.h src/inter.h src/airport_font.h src/icons.h src/runways.h
	mkdir -p .tools
	clang++ -std=c++17 -O2 simulator/frame.cpp -o .tools/frame


.PHONY: map-test
map-test: .tools/frame
	.venv/bin/python simulator/check_layers.py

.PHONY: release
FREENOVE_IMAGE := $(if $(PLATFORMIO_WORKSPACE_DIR),$(PLATFORMIO_WORKSPACE_DIR),.pio)/build/freenove/firmware.bin
release: build
	.venv/bin/python scripts/privacy.py --image "$(FREENOVE_IMAGE)"
	.venv/bin/python scripts/release.py --image "$(FREENOVE_IMAGE)"
	.venv/bin/python scripts/privacy.py --image dist/gigiradar-freenove.ota

.PHONY: ota-test
ota-test:
	mkdir -p .tools
	$(CXX) -std=c++11 -Wall -Wextra -Werror tests/ota_config.cpp -o .tools/ota-config-test
	.tools/ota-config-test
	.venv/bin/python tests/ota_package.py
	@if command -v node >/dev/null 2>&1; then node tests/ota_web.cjs; fi

.PHONY: refresh-test
refresh-test:
	mkdir -p .tools
	$(CXX) -std=c++11 -Wall -Wextra -Werror tests/refresh.cpp -o .tools/refresh-test
	.tools/refresh-test
	$(CXX) -std=c++17 -Wall -Wextra -pthread tests/providers.cpp -o .tools/providers-test
	.tools/providers-test

.PHONY: touch-test
touch-test:
	mkdir -p .tools
	$(CXX) -std=c++11 -Wall -Wextra -Werror tests/calibration.cpp -o .tools/touch-test
	.tools/touch-test

.PHONY: navigation-test
navigation-test:
	mkdir -p .tools
	$(CXX) -std=c++17 -O1 -Wall -Wextra -Werror=switch -pthread $(NAV_FLAGS) tests/navigation.cpp -o .tools/navigation-test
	.tools/navigation-test
