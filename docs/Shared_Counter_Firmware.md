# Shared Car and Gate firmware

The park uses one MQTT broker at `192.168.3.20:1883`. Both counters run the same connection, retry, handshake and transport code. Wi-Fi and MQTT can be unavailable while local counting continues. An existing private Car settings file supplies one endpoint. Gate reads its existing private profile. If that file contains multiple historical profiles, Gate selects the confirmed park address and port once. It never attempts the other profiles. If there are several and none matches, direct status reports `BROKER_NOT_CONFIGURED`. A single private profile also supports an isolated bench broker.

Both projects define the editable release value as `const char FWVersion[]` in `src/main.cpp`. Both use `MQTT_PUB_FIRMWARE` and `publishFirmwareVersion()` for the retained version. Existing Home Assistant topics are `msb/traffic/CarCounter/System/firmware` and `msb/traffic/GateCounter/System/firmware`. The client IDs remain `espCarCounter` and `espGateCounter`. Read-only `/storageStatus` exposes the same MQTT state and attempt counters on both. Slot 1 means the one configured endpoint and slot 0 means the first attempt has yet to start.

## What to compare when debugging

| Responsibility | Active source |
| --- | --- |
| Wi-Fi, broker retry, common connection announcement, firmware and Wi-Fi telemetry | `src/services/NetworkService.cpp` |
| Asynchronous handshake and socket ownership | `src/services/MqttConnection.cpp` |
| Bounded socket I/O and MQTT transport | `include/traffic/MqttSocket.h`, `src/services/MqttTransport.cpp` |
| Device-specific reconnect work | `src/services/CounterMqttSession.cpp`. Car restores its beam diagnostics. Gate subscribes to the Car entry total. |
| Ordered reconnect and heartbeat publication, common MQTT and HTTP diagnostics | `src/services/CounterTelemetry.cpp`, `src/services/CounterStatus.cpp`. |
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

## December 5 silent reporting recovery

In `26.12.05.3-review` each counter subscribes to its own `System/heartbeat/probe` topic below its existing device prefix. The installed account needs permission to publish and subscribe there. Home Assistant does not have to respond. The existing heartbeat still carries the same fields and the count topics keep their original meanings.

The counter sends a small non-retained message on this topic on connection and then at 15-second intervals while replies arrive. It compares the reply with a boot-specific nonce and sequence. A missing reply has a 45-second deadline from the send. Unrelated traffic and stale replies cannot extend it. On expiry the foreground closes only the MQTT socket. The existing background handshake retries the one configured broker and the counter republishes its current absolute counts and heartbeat. These timers are serviced by the running firmware loop. Power loss, loss of Wi-Fi or broker availability, and failures downstream of Mosquitto can still prevent live delivery.

Read-only `/storageStatus` reports `AWAITING_BROKER_ECHO` until the first matching reply, then `CONNECTED`. `mqttEchoTimeouts` counts unanswered probes that caused a socket reset since boot. A connection failing before a probe is sent is tracked by the existing connection diagnostics. The broker echo verifies a round trip through Mosquitto. A subscriber such as Home Assistant needs its own fresh heartbeat check to detect delivery failures on its connection.

In the loopback comparison, a real Mosquitto 2.0.21 broker and an independent subscriber stayed online. A host fault fixture silently discarded application publishes on the counter's first TCP session after the initial count of 3. Inbound messages and MQTT control packets continued. The fixture's local count changed to 283 and it continued trying to publish. With the previous `.2-review` code each subscriber remained at 3 throughout 110 simulated seconds. With `.3-review` both counters reconnected at about 65 seconds from process start, and their subscribers received 283. The counter processes did not restart. The hardware clock was simulated at ten times real time. This reproduces a delivery failure mode. The broker log alone cannot establish what prevented Gate from reconnecting during the earlier five-hour field gap.

The host regression exercises unanswered probes, stale tokens, normal callbacks, repeated healthy probes, a millisecond clock rollover and reconnection after an extended outage. Field acceptance uses a witnessed passage, the direct counter total and the corresponding Home Assistant count and fresh heartbeat. A broker round trip does not reconstruct missing historical live messages.

## Comparing both counters on December 6

On the installed `26.12.05.3-review`, MQTT Explorer's upper-left menu → **Topic Order → a-z** sorts the existing trees by name. In each device's `System` branch, compare `heartbeat`, `sd/health`, `journalHealth`, `journalArchive`, `journalFreeRecords` and `beamCaptureDropped`. Read the heartbeat's embedded time when using retained messages.

Starting in `26.12.06.1-review`, search MQTT Explorer for **System/status**. Open the value under `msb/traffic/CarCounter/System/status` or `msb/traffic/GateCounter/System/status`. Both use the same ordered JSON fields. The firmware publishes one retained snapshot on connection and at the existing heartbeat interval. Field groups are device and sample identity, daily and season counts, MQTT state and attempts, SD and journal status, then beam health. Use `boot` and `uptimeMs` to compare samples and the existing heartbeat's `now` for park time. An unrestored count is JSON null. `daily` and `show` mean daily entries and season show entries for Car, daily exits and season exits for Gate.

The read-only HTTP `/storageStatus` route uses the same formatter. It preserves its existing count fields and device-specific fields at the end. Both file managers show the shared tiles in the same order. Car's passage-debug save failures follow those tiles. Immediate retained counts, existing heartbeat schemas, Home Assistant topic spellings and the broker echo stay on their original paths. Device-specific settings, beam events and SD alarms continue to publish when they change. A broker replay or another publisher can deliver individual topics in a different order from a periodic batch.

The Gate field report at about 08:07 on December 6 showed `PREBOOT_PASSAGE_UNCONFIRMED`, `SD_RECOVERY_REQUIRED`, 2,228 free, zero daily exits and 6,185 season exits. Car showed idle maintenance, 3,248 free, one daily entry and 6,145 season show entries. The shared overnight worker raises that reason for an older pre-boot passage outside the certified clean interval with no matching verified individual recovery copy. The incident is persisted. A mounted SD and a healthy flash journal can coexist with that hold. The snapshots do not identify a particular missing CSV row.

For this incident, preserve Gate's `/GC/2026/ExitLog.csv`, `ShowSummary.csv`, `ShowSummaryBuckets.csv` and `ClosedCounts-20261205.bin` before reviewing December 5 against the captured passages. The web file manager's **Current season** view and filename download can fetch those individual files without listing the journal directory. Keep the flash evidence held during review. The [overnight journal procedure](NightlyJournal.md) describes how to verify recovery and acknowledge a completed inspection.
