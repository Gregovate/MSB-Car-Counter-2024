# MSB Car Counter 2024 Documentation

**Firmware Refactoring Part 4** — [Live time servers, status and RTC recording safeguards](docs/Part4-Time.md). Build this branch for Car 2026.12.17.3. The detector notes below describe earlier releases.

**Car 2026.12.17.2 uses Gate’s PassagePolicy directly.** HA sets the elapsed delay from A. A may clear before qualification. B must be blocked at qualification, and its release counts. Arches and OLED follow decisions. Build Car only from `review/car-captured-repair-20261217`. [Validation, known split risk and field procedure](docs/Car_Captured_Repair_20261217.md)

**Input comparison.** The operator reports matching through-beam sensors, optocouplers and wiring. Car .2 and .3 use Gate's plain `INPUT` mode on GPIO 33 and 32. [Control build 2026.12.16.1](https://github.com/Gregovate/MSB-Car-Counter-2024/tree/9945112323cc687944bbb5ddd6bd98d5f88ba426) uses internal pulldowns and the .2 detector.

**Historical .16.2 rule, superseded.** A must be observed before B. B must be blocked at qualification. A second vehicle may start its own A timer before the previous B release. A held continuously across a count cannot count again. B must be clear for at least 100 ms after a qualified release before another B cycle is eligible. [False counts and controls](docs/incident-2026-12-15-car.md) · [Prior Car and Gate comparison](docs/Shared_Counter_Firmware.md#shared-vehicle-detector)

Firmware **2026.12.12.2** automatically clears an unconfirmed close when the saved files match flash. The counter frees verified journal space overnight and keeps a restart checkpoint. See [automatic cleanup and daily backups](docs/NightlyJournal.md) and the [rollover checks](docs/OPERATING_CONTRACT.md#verify-the-day-that-closed-202612121).

Use `YYYY.MM.DD.revision` for `FWVersion` in [src/main.cpp](src/main.cpp). Start at 1 on each local release date and increment for each distinct build released that day. Reflashing the same binary keeps its version. Describe changes in the changelog at the top of that file.

A alone or B alone cannot count a vehicle. Daytime passages advance live daily and hourly MQTT counts and exercise detector feedback. HA-controlled daily resets and official show recording retain their separate windows. This counter downloads `EnterShowSummary.csv` and `EnterShowSummaryBuckets.csv`. Existing HTTP and SD paths are unchanged. The occupancy viewer explains how individual timestamped passages determine the hourly peak and identifies the counter reporting an archive error. File manager and report controls use Car red or Gate blue. Both report downloads and their HTML/print views convert existing legacy season rows on read. The original files remain available in the season folder.

**November 25 release history.** The paired release **26.11.25.1** changed only the embedded version. The preceding Car .32 and Gate .25 builds were reported installed.

**November 25 handoff for Firmware Refactoring Analysis Part 2.** Resume from `main` in all three repositories. Home Assistant owns the schedule, offsets and dated extension. Both counters consume those settings and return applied state, traffic observations and recording health. The November 24 source baseline was Car .31 / Gate .24. Production testing has been limited. Friday, November 27 is the first public-night field evaluation. November 24 telemetry confirmed both installed versions in TEST. Record Friday’s production observations in the linked system check.

[Show Controls integration and Friday checks](https://github.com/Gregovate/MSB-Show-Controls/blob/main/docs/friday-system-check.md) · [Peer firmware operating contract](https://github.com/Gregovate/MSB-Gate-Counter-2025/blob/main/docs/OPERATING_CONTRACT.md)

[Part 2 firmware release and Friday cutover](docs/Production_Cutover_20261124.md)

**Start here:** [Authoritative Car/Gate operating contract](docs/OPERATING_CONTRACT.md) — HA schedule, show-only logging, November 27 test-to-production cutover, Gate's 13-minute travel-time rationale, and implementation status. This overrides historical 24/7 logging notes.

## Overview

[Car and Gate beam geometry](docs/beam-geometry.md) includes the field sketch and December 17, 2026 measurements for both lanes.
The MSB Car Counter 2024 is a sophisticated vehicle traffic monitoring system designed to manage park capacity and traffic flow. It uses an ESP32 microcontroller paired with sensors and advanced software to detect, log, and publish real-time vehicle data.

---

## Features

### Vehicle Detection
- **Beam Sensors**: Accurate vehicle detection using IR beam sensors.
- **State Machine Logic**: Uses A to start timing and B to complete a qualified passage.

### Data Management
- **Real-Time Logging**: Logs hourly, daily, and show-specific vehicle counts to an SD card.
- **Data Recovery**: Retains counts and settings across reboots for persistence.

### Environmental Monitoring
- **Temperature and Humidity**: Records and publishes environmental data using a DHT22 sensor.

### Networking and Integration
- **MQTT Protocol**: Publishes vehicle counts, environmental data, and status updates to an MQTT server.
- **WiFi Support**: Connects to multiple WiFi networks via WiFiMulti for seamless operation.
- **OTA Updates**: Enables firmware updates over the air with ElegantOTA.

### Real-Time Display
- **OLED Display**: Displays live vehicle counts, temperature, and system status.

---

## Operator toolbox

**Collect both passage logs for a count audit.** Run this command on any park PC. The same [PowerShell collector](tools/Collect-CounterPassageLogs.ps1) ships with both counter repos. Close the counter File Manager tabs while it reads their active season directories.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "C:\MSB-GitHub\MSB-Car-Counter-2024\tools\Collect-CounterPassageLogs.ps1"
```

Upload the ZIP at the printed path under `%LOCALAPPDATA%\MSB-Recovery`. A complete ZIP contains the original season files `EnterLog.csv` and `ExitLog.csv`. If a counter fails twice, the collector labels a single-log archive `-PARTIAL.zip` and reports the error.

## Setup Instructions

### Firmware update addresses

[Gate · 192.168.3.30](http://192.168.3.30/update) and [Car · 192.168.3.31](http://192.168.3.31/update) have distinct update destinations. Both projects name their binary `firmware.bin`. To skip the manual file picker, use the address-labeled **Flash over Wi-Fi** action below. [Chrome labels for the browser updater](docs/Counter_IP_Labels.md) work with the installed firmware.

### Building and flashing from any park PC

On the Show PC, laptop and Office PC, open this checkout at `C:\MSB-GitHub\MSB-Car-Counter-2024`. All MSB repositories follow the same [Windows repository setup](https://github.com/Gregovate/MSB-Show-Controls#windows-repository-setup).

The laptop, Show PC and Office PC share one private build folder. On the laptop, create `G:\Shared drives\Display Folders\Arduino Code\MSB-Counter-Private` with access limited to firmware maintainers. Copy these items into it once.

| Inside the shared folder | Copy from the laptop |
|---|---|
| `CarCounter\secrets.h` | Car project’s `include\secrets.h` |
| `GateCounter\secrets.h` | Gate project’s `include\secrets.h` |
| `lib\ElegantOTAPro-3-1-4\` | The entire ElegantOTA Pro library folder, including its `src` folder and package files |

Pull the current `main` in each counter checkout on the PC you are using. The Windows build uses a project's own `include\secrets.h` when present. On a PC without that file, the compiler reads the matching Car or Gate header directly from the shared folder. Keep the drive mounted for those builds.

Open this counter's existing checkout in VS Code. Its folder can have any name or location. In PlatformIO, expand **Project Tasks → az-delivery-devkit-v4**.

- **General → Build** compiles locally. The first Windows build with a missing ElegantOTA Pro library takes the licensed package from the shared folder and verifies its copy in this project's Git-ignored `lib` directory. Later builds use the local copy.
- **Custom → Car 192.168.3.31 - Flash over Wi-Fi** builds the firmware, verifies the device identity, sends the image once through ElegantOTA, and waits for the new boot and firmware version. Select this action when ready to reboot the counter. A completed update prints `VERIFIED`. Car uses `192.168.3.31` and Gate uses `192.168.3.30`.
- From the PlatformIO terminal in the project, the equivalent commands are `pio run` and `pio run -t flash_wifi`. The ordinary PlatformIO Upload target remains available for USB.

PlatformIO installs the same AsyncTCP 3.3.2 and ESPAsyncWebServer 3.6.0 versions for both projects. The two park headers and the licensed library stay outside Git. To select a different licensed source explicitly, set `MSB_ELEGANTOTA_SOURCE` to the package directory, its header or its ZIP. A workstation needs the PlatformIO toolchain and access to the counter's IP for Wi-Fi flashing.

### Hardware Requirements
- ESP32 (DOIT DevKit V1 recommended)
- DHT22 sensor
- IR beam sensors
- OLED display (128x64 resolution)
- SD card module

### Software Requirements
- Arduino IDE with required libraries:
  - `ArduinoJson`, `PubSubClient`, `Adafruit_GFX`, `Adafruit_SSD1306`, `RTClib`, `DHT`, `NTPClient`

### Configuration
- Update `secrets.h` with WiFi credentials.
- Configure MQTT topics and server details.

### Deployment
- Upload the firmware using Arduino IDE.
- Monitor the system via Serial Monitor for debugging.

---

## Key Metrics
- **Hourly and Daily Vehicle Counts**
- **Show-Specific Counts and Summaries**
- **Environmental Data (Temperature and Humidity)**

---
## Documentation

For more detailed information about specific components, see the following:

- [MQTT Reset Topics](docs/mqtt_reset_topics.md): Detailed descriptions of MQTT reset topics and their payloads.
- [Changelog](docs/changelog.md) for Car Counter releases.

---

## Contact
**Greg Liebig**  
Email: `greg@engrinnovations.com`

