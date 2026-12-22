# GigiRadar

ESP32-S3 desk flight tracker firmware. The ESP32-S3 fetches traffic, map tiles, precipitation, METAR and TAF over Wi-Fi directly. The 240×320 RGB565 display, navigation, map layers, aircraft classification, location searches and weather decoding run from the same C++ firmware sources on the board and in the browser. The board and simulator store settings independently.

## On the board

- The bottom tabs open **Radar**, **Weather** and **Settings**. Tap Radar again to recenter. Drag the map to pan, pinch to zoom, or tap − and + above the map for levels 7 through 14. The display remembers the zoom level. Tap **Settings → Theme** to switch between dark and light mode. Tap the top-right button to toggle precipitation. When disabled it reads **WX**. When enabled it shows the selected station’s [METAR flight category](https://aviationweather.gov/impactboard/help.html). Green indicates VFR, blue MVFR, red IFR and magenta LIFR. **N/A** means the observation or category is missing, old or unavailable. The category describes the station, independent of rain on the map. The traffic badge shows **Rain**, **No echo** or **WX N/A** for the radar layer. No echo does not guarantee clear weather.
- Tap an aircraft to select it on the map. Tap the callsign in the bottom flight strip to see a photo, flight details and the estimated airport pair. Tap the city pair for a map of the estimated direct route, last observed ADS-B position and straight-line distance remaining in nautical miles. Back returns to details, then to the radar. Swipe the flight strip horizontally to change aircraft. The selected plane is green. Amber marks airliners, cyan marks general aviation, and violet marks helicopters.
- Violet runway symbols identify airports. Tap a symbol or its ICAO label for Weather at that airport. Returning to Radar preserves the map center, zoom and preset. The map shows up to five airports, prioritizing saved airports and hiding overlapping labels. Remaining markers come from nearby NOAA stations with an IATA code and METAR service. A runway symbol marks the airport location only.
- Open Weather or swipe up from the flight strip for a decoded METAR. Tap **MET/TAF** for the raw reports. Tap **Wind** on the summary or **RWY** for a north-up schematic. Tap the diagram to cycle through NOAA runway pairs. The cyan arrow points downwind using a fresh directional observation. **In use** only reflects explicit runway-use remarks in the METAR. It is usually unknown. Swipe horizontally to browse pages. Tap Weather again for the summary, or swipe down for Radar.
- Tap the airport code in the header or **Settings → Locations** to pick a preset. Tap the page counter to switch between two pages of six slots. **Search or edit location** starts from the current map center. Choose **Find city**, **Find airport** or **Edit coordinates**. The keypad accepts signed decimal degrees. Latitude is limited to ±85° for Web Mercator and longitude to ±180°.
- Airport results with an ICAO tag update the weather station. Cities, coordinate edits and results without an ICAO tag retain the previous station. Tap **Weather station** to change the four-letter identifier. **Preview** moves the map temporarily. **Save preset** lets you choose and confirm a replacement slot. Tap Radar again to return to the selected saved location.
- **Settings → Display** shows red, green, blue and white swatches on a dark background. Use **Invert colors** if the image looks like a negative. **Rotate 180 degrees** flips both the panel and touch coordinates. Both preferences are saved. The default is portrait rotation 0 with ILI9341 inversion enabled for the IPS panel.
- The device needs HTTPS and a synchronized clock. Traffic, map and weather queries disclose the requested area or station to third parties. Use this personal display for desk viewing only. Observations, forecasts, radar coverage, identification and routes may be incomplete or delayed.

### Data providers

Open **Settings → Data Providers**. The first page covers traffic and weather. The second covers precipitation, tiles, routes and aircraft. Tap a service to cycle its primary, secondary, automatic failover and timing options. Changes save locally. With failover enabled, other compatible sources follow the selected pair. A service with only one supported feed has its source controls disabled.

| Service | Default sources | Default behavior |
| --- | --- | --- |
| Traffic | [adsb.fi](https://adsb.fi/) → [OpenSky Network](https://opensky-network.org/) → [ADSB.lol](https://www.adsb.lol/docs/open-data/api) | 5 seconds on Radar and while following a plane, 15 seconds after a minute without input. The [adsb.fi limit](https://github.com/adsbfi/opendata) is one request per second. |
| METAR and TAF | [NOAA Aviation Weather Center](https://aviationweather.gov/data/api/) | Separate 3 and 15 minute timers. Only fresh METARs supply VFR, MVFR, IFR and LIFR. |
| Local weather | [Open-Meteo](https://open-meteo.com/) | Temperature, humidity, precipitation and clouds for the map center every 15 minutes. Swipe to the last Weather page. |
| Weather radar | [RainViewer](https://www.rainviewer.com/api/weather-maps-api.html) | Transparent radar overlay every 10 minutes when enabled. |
| Maps | [Powered by Geoapify](https://www.geoapify.com/map-tiles/), © [Stadia Maps](https://stadiamaps.com/) and © [OpenMapTiles](https://openmaptiles.org/), © [Thunderforest](https://www.thunderforest.com/) Outdoors, © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright) | On-demand 256 × 256 PNGs. Providers without required keys are skipped. The default chain ends with the public OSM service. |
| Routes | [HexDB](https://hexdb.io/) → [ADSBdb](https://www.adsbdb.com/) → [VRS standing data](https://github.com/vradarserver/standing-data) | On selection by callsign. |
| Aircraft | [HexDB](https://hexdb.io/) → [ADSBdb](https://www.adsbdb.com/) | On selection by Mode-S address. Photo credits appear with the image when available. |

**Status & API keys** shows the last HTTP outcome and latency, any retry wait and estimated daily and monthly usage. **Next provider** cycles through the compatible sources, including providers outside the selected pair. Keys are local to the current browser profile or device. The touchscreen accepts up to 128 printable, non-space ASCII characters per field. Paste directly in the browser credential editor. Saving a blank entry removes that field. Local storage and device preferences are unencrypted. Keep credentials, browser profiles, screenshots and logs out of Git.

Use **Client ID** and **Secret** for OpenSky OAuth. The [OpenSky credit schedule](https://openskynetwork.github.io/opensky-api/rest.html) allows 400 anonymous or 4,000 standard credits per day. Each request costs one to four credits based on area. ADSB.lol starts at 500 daily requests. Select the applicable daily allowance after entering a key. Other default ceilings follow the free plans of [Open-Meteo](https://open-meteo.com/en/pricing), [Geoapify](https://www.geoapify.com/pricing-details/), [Stadia Maps](https://stadiamaps.com/products/maps/) and [Thunderforest](https://www.thunderforest.com/pricing/).

Estimates count local attempts and roll over at UTC day and month boundaries. The device checkpoints totals every 15 minutes to reduce flash writes. Restarting between checkpoints can lose some counts. Other users, devices, tabs and account-wide usage are outside these counters. HTTP 429 and Retry-After pause the affected source. Workers reuse HTTPS connections where possible and back off independently. The board keeps up to two reusable feed sockets. Only one feed performs HTTPS I/O at a time. On a cold radar start, traffic goes first, tiles wait 400 ms and background weather waits about 1.1 seconds. Workers share CPU time with the idle task. The ESP-IDF trust bundle verifies HTTPS certificates.

The map worker loads visible tiles only, starting with cached areas. It keeps up to 12 decoded tiles in PSRAM and reserves LittleFS for up to 24 viewed OSM tiles under the [OSM tile policy](https://operations.osmfoundation.org/policies/tiles/). It initializes only an erased data partition. Third-party keyed tiles stay in memory subject to cache headers. The browser transport keeps viewed OSM tiles locally for seven days. Route, aircraft and photo responses share a bounded 16-entry PSRAM cache of up to 384 KiB, with a default lifetime of up to 24 hours. Expiration, eviction, restart and provider cache directives may shorten this. Tap **Clear cache** twice to purge local feed caches while preserving credentials, presets, calibration and usage estimates.

### Aircraft details

The flight card shows cities with the airport codes for reference. If a city is missing, enabled route fallbacks can supply it only when the callsign and both ICAO airport codes match. Otherwise the display uses the airport name. The dashed green line estimates the direct great-circle route. The cyan trace joins actual ADS-B fixes seen by this display, up to 48 per aircraft. The marker on the route follows the latest matching fix. Interpolation smooths the main radar between samples and never adds observations to the trace. An old fix is labeled on the route. Callsigns can be reused. The firmware rejects geographically implausible matches and shows **Route unavailable** when no plausible pair is available. An illustration stands in when the photo cannot be loaded.

PNG decoding uses LodePNG in lib/lodepng. JPEG decoding uses [stb_image](lib/stb/stb_image.h).

## Navigation flow

The [state machine](src/navigation.h) owns screen transitions. The firmware and browser use the same event handlers. Back from Locations returns to the tab that opened it. Selecting a preset resumes the last Radar or Weather tab. Preview and a confirmed replacement open Radar.

```mermaid
flowchart TD
    Tabs[Radar / Weather / Settings] --> Locations
    Radar -->|Tap aircraft to select| Radar
    Radar -->|Tap flight strip| Aircraft
    Radar -->|Tap airport marker| Weather
    Weather -->|Swipe down| Radar
    Aircraft -->|Airport pair| Route
    Route -->|Back| Aircraft
    Aircraft -->|Back| Radar
    Locations -->|Search or edit location| Center[Map center]
    Locations -->|Select preset| Last[Radar or Weather]
    Center -->|Find city or airport| Search
    Search -->|Submit| Results
    Results -->|Select| Center
    Results -->|No match or unavailable| Coordinates
    Center --> Coordinates
    Coordinates -->|Set| Center
    Center --> Station[Weather station]
    Station -->|Save airport| Center
    Center -->|Preview| Radar
    Center -->|Save preset| Slots[Choose slot]
    Slots --> Confirm[Replace preset]
    Confirm -->|Cancel| Slots
    Confirm -->|Replace| Radar
    Settings --> Providers[Data Providers]
    Providers --> Service[Configure service]
    Service --> Status[Status and API keys]
    Status --> Credential
    Credential -->|Save or Back| Status
    Settings --> Updates
    Updates -->|Configure| UpdateSettings[Update settings]
    UpdateSettings --> Entry[Source or interval]
    Entry -->|Done or Back| UpdateSettings
    UpdateSettings -->|Save or Back| Updates
    Settings --> WiFi[Wi-Fi]
    Settings --> Display
    Display --> Calibration[Touch calibration]
```

Coordinates returns to the screen that opened it on Back. Cancelling a search discards late results. Losing Wi-Fi cancels the current interaction and reconnects before returning to Radar. Unsaved edits are discarded on reconnect.

Run `make navigation-test` to enumerate screen and event combinations, including return destinations, and replay every permitted transition through the firmware with simulated peripherals. The release workflow checks these paths under AddressSanitizer and UndefinedBehaviorSanitizer. Adding a transition without exercising it fails the test.

## Touch calibration

Open **Settings → Display → Calibrate touch**. Tap and release each of the four corner targets, then the center. Tap **Save** to store the adjustment. The same correction applies to taps, pans and pinches after rotation or restart. Cancel leaves the previous calibration in place. To restore the original mapping choose **Reset → Save** on the target screen.

## Firmware updates

Open **Settings → Updates** on the radar. The screen shows the running build, slot, local web address and an eight-digit pairing code. Tap the code panel to generate another code. Codes expire in ten minutes, after five incorrect attempts, or at reboot.

1. Connect your phone or computer to the same trusted Wi-Fi. Open the displayed `http://` address, then enter the code. The local management page uses plain HTTP. Keep the port private and avoid credentials in download URLs.
2. Select a signed `.ota` file and choose **Upload and install**, or choose a download source below. Keep power connected. A successful transfer restarts the display.
3. Allow about 20 seconds for startup, then reopen **Settings → Updates** to verify the build. The USB console also accepts `OTA-STATUS` at 115200 baud. State 1 means a trial boot, 2 means confirmed, and −1 is normal for the initial USB image.

Use **Configure** on the touchscreen or **Update settings** on the paired web page. The board saves these choices in a separate NVS namespace.

| Source | What to enter |
| --- | --- |
| Upload | Default. Use the paired web page to send a package. |
| URL | The full HTTPS URL of the signed package. Direct HTTP works only with a literal private LAN IPv4 address, using the form `http://<LAN-IP>:8000/gigiradar-freenove.ota`. LAN HTTP redirects are disabled. |
| GitHub | A public `owner/repository`. Attach `gigiradar-freenove.ota` to the latest published release. The board follows the [GitHub latest release download link](https://docs.github.com/en/repositories/releasing-projects-on-github/linking-to-releases). |

Save changes before checking. **Check** requests the signed 128-byte package header. An available build enables **Install** on the display. The browser also offers **Install latest**. Enter a check interval of 1–10080 minutes, or 0 to disable the timer. The first automatic check runs after one interval. Enable **Auto install** separately to allow automatic restarts. Both options default to off. HTTPS needs a synchronized clock and a certificate trusted by the ESP-IDF bundle. The simulator lets you edit its own settings and cannot flash the board.

### Build a release

1. Increase `GIGI_BUILD` in [src/version.h](src/version.h) to a unique, higher positive integer. The number inside the signed file determines upgrade order, independent of GitHub tags.
2. Run `make ota-test` and `make release`. The latter builds the Freenove application and signs it with ECDSA P-256 using Python's cryptography package.
3. Distribute only `dist/gigiradar-freenove.ota` for updates. Raw PlatformIO binaries are for USB provisioning. Bootloader or partition layout changes require USB.

**Back up the private signing key securely.** It lives outside the project at `~/.config/gigiradar/signing.pem` with owner-only permissions. Keep it out of releases and source control. Set `GIGI_SIGNING_KEY` to use a protected copy elsewhere. The firmware embeds only [the public key](src/ota_public.h). The signing tool checks that the binary contains the matching public key. If you lose the private key, provisioning a new trust key requires USB. The one-time `.venv/bin/python scripts/release.py --init` command refuses to overwrite an existing key or header.

### GitHub releases and privacy

Set up the repository hooks after cloning. Use the nonpersonal project identity for both author and committer.

```sh
git config --local user.name "GigiRadar Firmware"
git config --local user.email "firmware@gigiradar.invalid"
git config --local core.hooksPath .githooks
```

Review all outgoing changes and run `python3 scripts/privacy.py` before committing. The local hooks check the index, outgoing commit metadata and file types. They supplement manual review. Read [AGENTS.md](AGENTS.md) before publishing.

The [release workflow](.github/workflows/release.yml) runs on lightweight version tags matching the build number in [src/version.h](src/version.h). Push the reviewed commit, then push a tag such as `v4`. For a manual run, select the matching tag. CI runs offline tests, builds the application and checks it for sensitive data before publishing a USB application binary and SHA-256 checksum. The binary targets the existing Freenove partition layout.

The trusted maintainer signs the reviewed release locally. Verify the release tag, source and checksum, then run `.venv/bin/python scripts/release.py --image dist/gigiradar-freenove.bin` and `python3 scripts/privacy.py --image dist/gigiradar-freenove.ota`. Attach the checked `gigiradar-freenove.ota` as a release asset. Devices can install the release wirelessly once that asset is present. Never upload the private signing key.

### Rollback and recovery

The 16 MB Freenove partition table has two 6.25 MiB application slots. The updater verifies the target, signed build and SHA-256 digest, streams into the inactive slot, then checks the image before changing the boot target. An interrupted or damaged upload leaves the active image selected. Application signatures protect this OTA path. Hardware Secure Boot and flash encryption are separate and remain disabled.

On the next boot the watchdog and [ESP-IDF rollback mechanism](https://docs.espressif.com/projects/esp-idf/en/v4.4.8/esp32s3/api-reference/system/ota.html) protect the pending image. Confirmation requires at least 15 seconds of progress, 100 loop passes, usable settings, display memory, a responding touch controller, Wi-Fi station mode and the update service. External data providers can be offline. A reset before confirmation returns to the previous bootable slot. The board remembers the failed build and rejects it and older builds. Publish the fix with a higher number. This guard covers the trial period only. For recovery after confirmation, use a newer signed release or USB.

### USB startup diagnostics

Send `OTA-STATUS` followed by a newline for the active build and failed version. Starting with build 7, `OTA-DIAG` reports local startup checkpoints including elapsed milliseconds, free heap and task stack headroom. The stage numbers in order from 1 through 10 are boot, panel, Wi-Fi, service, workers, traffic, tiles, weather, rejected and verified. Network stages record each worker's first exchange. A checkpoint identifies progress and cannot by itself establish the cause of a crash.

Trial checkpoints use two alternating NVS entries. They survive a rollback to v5, although v5 cannot display them. On supported panic resets, a v7 or later recovery firmware saves a compact task and program-counter summary from the core dump. A matching failed-image fingerprint allows it to retain a separate rollback summary. An older recovery firmware can still overwrite the raw crash dump. Keep device diagnostics private.

## Online location search

Map tiles and geocoding are © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright). Only submitted place searches go to Nominatim. Queries are cached in memory. There is no bundled city directory. Avoid submitting private addresses or other personal data.

Read the [Nominatim usage policy](https://operations.osmfoundation.org/policies/nominatim/) before deployment. This personal desk display uses explicit searches, no autocomplete, an identifying user agent and local throttling. The public endpoint has an aggregate limit of one request per second across the application. Avoid simultaneous searches across devices. Use a shared rate-limited proxy or a dedicated service for multiple devices.

To change to a compatible HTTPS Nominatim host, set `GIGI_OSM_HOST` before starting the simulator. On the board, send `OSMHOST hostname` with a newline over the USB serial console and restart. Use a DNS name only, with the /search endpoint and a certificate trusted by the firmware.

## Interactive simulator

The optional ignored file `.tools/simulator-airports.json` supplies local presets on this computer. Use a JSON array with one row per airport in the order `[name, ICAO, latitude, longitude]`. Only empty slots on page two are filled by default. To refresh existing imports, supply an object with arrays named `presets` and `previous`. Only slots that still match their previous row exactly are replaced. Set `showFirst` to true to show the imported group on page one without changing storage indices. The optional `other` array replaces up to six untouched factory presets. All local choices stay out of distributed firmware and Git.

Run `make setup` on a fresh machine. Use Python 3.10+ for `./scripts/setup-browser.sh` to install the project-local Emscripten SDK. Then run `make simulator` and open [GigiRadar](http://127.0.0.1:8765/). The server binds to loopback and supplies the cross-origin isolation headers needed by the WebAssembly worker. Use a modern browser with shared memory support.

- `make browser` builds src/main.cpp and the same C++ headers and PNG decoder for WebAssembly. Reload the tab after rebuilding. The simulator runs setup and loop, with browser adapters for the LCD, touch, timers, storage, network and tasks. A Python transport forwards only supported feed requests. It caches viewed OSM tiles locally for seven days. The browser has separate saved presets from the physical board and uses a simulated Wi-Fi network. No Wi-Fi password is needed.
- Touch, drag or click the display. The mouse wheel and +/− zoom. Left and right browse flights or reports. M switches between radar and weather. You can type in the location editor and use Tab for the next coordinate. The 1× and 2× buttons resize the display only.
- Browser and board builds target different processors. The simulator does not reproduce physical panel inversion, USB, radio behavior, memory limits or actual touchscreen timing. Use the board for those tests. QEMU remains a separate serial smoke test.
- `make map-test` runs offline regression tests. Run `.venv/bin/python scripts/font.py` to regenerate the firmware glyphs from the bundled Inter font. Run `.venv/bin/python scripts/airport_font.py` for the heavier Inter airport codes. Run `.venv/bin/python scripts/icons.py` to regenerate the antialiased weather, navigation and runway symbols.
- For an end-to-end browser check with Chrome and Node.js installed, start the simulator, then run `npm install --prefix .tools/ui-browser playwright-core` and `NODE_PATH=.tools/ui-browser/node_modules node tests/navigation_web.cjs`. Run `NODE_PATH=.tools/ui-browser/node_modules node tests/providers_web.cjs` to exercise failover, OAuth, key isolation, cache clearing and route validation. Both checks use isolated profiles and simulated feeds.

## Join a network

1. Choose a visible 2.4 GHz network. Bars indicate signal strength. Use Next and Prev to page through results, or Rescan to refresh.
2. Enter a WPA2 personal passphrase of 8–63 printable ASCII characters. Shift toggles case, 123 and #+= open numbers and symbols, Delete removes the last character, and Show reveals the password until hidden or submitted. For open networks, confirm Connect without a password.
3. Tap Connect and wait up to 18 seconds for an IP address. If the attempt times out, select Edit login or Networks.
4. The device saves one successful login in local Preferences (NVS) and tries it on restart. The development build does not enable flash encryption. Passwords are not printed to serial. Choose Forget and confirm to remove the saved login. Choose network disconnects and starts a new scan, keeping the previous login until a new connection succeeds.

After connection the map opens automatically. Choose **Settings → Wi-Fi** for network status and **Choose network** for selection. The connected screen confirms a local IP address. It does not check internet access or handle captive portal sign-in. Hidden SSIDs and enterprise authentication are not supported.

## Apple Silicon Mac

With Xcode Command Line Tools and Python 3.9 installed, run these from the project directory.

- `make setup` installs PlatformIO and esptool in .venv, resolves packages through ~/.platformio and installs Espressif QEMU and its libraries in .tools. Run once on a new Mac.
- `make test` builds both images and checks the greeting and uptime over the emulated UART. Allow six seconds after compilation.
- `make emulate` starts an interactive ESP32-S3 session. Press Ctrl+A then X to quit.
- `make build` builds the hardware firmware in .pio/build/freenove.

The QEMU target uses a fresh 4 MB DIO flash image on each run. It runs the original serial hello-world smoke test only. Test Wi-Fi and the touchscreen on hardware. See [Espressif QEMU documentation](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/tools/qemu.html).

## Physical test

Assumes the [Freenove FNK0104AB](https://github.com/Freenove/Freenove_ESP32_S3_Display) 2.8-inch ILI9341 variant with 16 MB flash and 8 MB octal PSRAM. Verify the model before writing. Pin mapping follows this [hardware reference](https://github.com/Apollovishwas/claude-pet/blob/main/HARDWARE.md).

| Interface | GPIO |
| --- | --- |
| SPI MOSI / MISO / clock | 11 / 13 / 12 |
| Display CS / DC / backlight | 10 / 46 / 45 |
| FT6336U SDA / SCL / reset | 16 / 15 / 18 |

1. Connect the native USB port with a data cable. Run `.venv/bin/pio device list` to identify the port and set the local shell variable `SERIAL_PORT` to that value.
2. When ready to replace the current firmware and partition table, run `make upload PORT="$SERIAL_PORT"` using the detected port.
3. Run `make monitor PORT="$SERIAL_PORT"` at 115200 baud. Reset the board to see startup, scan counts and connection status. Press Ctrl+C to exit.
4. Follow the network setup above. Confirm the selected network and IP address on screen. Power-cycle to check automatic reconnection.

TFT_eSPI may warn about TOUCH_CS. This board uses separate I²C touch polling in src/main.cpp. Keep USE_FSPI_PORT enabled for the ESP32-S3 display.
