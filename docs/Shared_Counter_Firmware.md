# Shared Car and Gate firmware

The park uses one MQTT broker at `192.168.3.20:1883`. Both counters run the same connection, retry, handshake and transport code. Wi-Fi and MQTT can be unavailable while local counting continues. An existing private Car settings file supplies one endpoint. Gate reads its existing private profile. If that file contains multiple historical profiles, Gate selects the confirmed park address and port once. It never attempts the other profiles. If there are several and none matches, direct status reports `BROKER_NOT_CONFIGURED`. A single private profile also supports an isolated bench broker.

Both projects define the editable release value as `const char FWVersion[]` in `src/main.cpp`. Both use `MQTT_PUB_FIRMWARE` and `publishFirmwareVersion()` for the retained version. Existing Home Assistant topics are `msb/traffic/CarCounter/System/firmware` and `msb/traffic/GateCounter/System/firmware`. The client IDs remain `espCarCounter` and `espGateCounter`. Read-only `/storageStatus` exposes the same MQTT state and attempt counters on both. Slot 1 means the one configured endpoint and slot 0 means the first attempt has yet to start.

## What to compare when debugging

| Responsibility | Active source |
| --- | --- |
| Wi-Fi, broker retry, common connection announcement, firmware and Wi-Fi telemetry | `src/services/NetworkService.cpp` |
| Asynchronous handshake and socket ownership | `src/services/MqttConnection.cpp` |
| Bounded socket I/O and MQTT transport | `include/traffic/MqttSocket.h`, `src/services/MqttTransport.cpp` |
| Device-specific reconnect work | `src/services/CounterMqttSession.cpp`. Car publishes entries and restores arch/beam diagnostics. Gate subscribes to Car entries and publishes exits and occupancy. |
| Saved settings layout | `include/traffic/DeviceBrokerConfig.h`. No private file edits are needed. |

For a paired source change, run the host tests and the peer check from each repository. The check compares active C++ source and headers in `src` and `include/traffic`. New differences fail unless explicitly recorded in `tests/counter_source_roles.json`. That file distinguishes hardware-specific code from modules that still combine shared and device-specific work. Passage detection, count publishing, scheduling and storage still contain such differences. Matching file names alone did not establish parity in the earlier refactor.

From Gate's checkout with the standard project folders side by side:

```powershell
python tools/verify_modular.py --peer ../MSB-Car-Counter-2024
python -m unittest discover -s tests -p "test_*.py"
```

From Car's checkout:

```powershell
python tools/verify_modular.py --peer ../MSB-Gate-Counter-2025
python -m unittest discover -s tests -p "test_*.py"
```

## December 5 single-broker test

The checked-in broker regression runs through the production reconnect code and each device's actual session hooks. It exercises startup offline, loss of an established connection, worker creation failure, Wi-Fi recovery, a new count while offline and a second disconnect. Gate also exercises its required entrance subscription and its legacy settings format. The host socket test separately checks partial packets and backpressure.

With Mosquitto 2.0.21 on loopback, PubSubClient 2.8 and a host TCP adapter, an independent subscriber received the current absolute count after a broker restart from the installed December 5 Gate source and from both candidate sources. That ordinary single-broker restart did not reproduce Saturday's hours-long outage. The Gate incident record distinguishes the observed reporting gap from the earlier multiple-broker laboratory result. ESP32 builds and field acceptance of this paired revision remain outstanding.
