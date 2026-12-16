# Shared Car and Gate firmware

The park uses one MQTT broker at `192.168.3.20:1883`. Both counters run the same connection, retry, handshake and transport code. Wi-Fi and MQTT can be unavailable while local counting continues. An existing private Car settings file supplies one endpoint. Gate reads its existing private profile. If that file contains multiple historical profiles, Gate selects the confirmed park address and port once. It never attempts the other profiles. If there are several and none matches, direct status reports `BROKER_NOT_CONFIGURED`. A single private profile also supports an isolated bench broker.

Both projects define the editable release value as `const char FWVersion[]` in `src/main.cpp`. Both use `MQTT_PUB_FIRMWARE` and `publishFirmwareVersion()` for the retained version. Existing Home Assistant topics are `msb/traffic/CarCounter/System/firmware` and `msb/traffic/GateCounter/System/firmware`. The client IDs remain `espCarCounter` and `espGateCounter`. Read-only `/storageStatus` exposes the same MQTT state and attempt counters on both. Slot 1 means the one configured endpoint and slot 0 means the first attempt has yet to start.

## Shared vehicle detector

### December 16 review

The operator reported the same Baomain E3F-10DN3/E3F-10L through-beam pairs, optocouplers and wiring arrangement on both counters. December 16 screenshots show Car 2026.12.16.2 at 192.168.3.31 and Gate 2026.12.14.1 at 192.168.3.30. The [sensor checks](#through-beam-sensors-and-field-checks) below distinguish the receiver output from the level at the ESP32.

Both projects retain the same capture and raw MQTT code. They use different paths to decide which passages count. Check the installed version and each device's applied delay before comparing them.

| Behavior | Car 2026.12.16.2 | Gate 2026.12.14.1 |
| --- | --- | --- |
| Beam A / B | GPIO 33 / 32, both `INPUT` | GPIO 32 / 33, both `INPUT` |
| Decision | Polled `CarDetector` in `LivePassage.h` | `BeamTimeline` and `PassagePolicy.h` |
| Timing | One continuous debounced A interval at the applied delay, with a 100 ms floor | Elapsed time from A, with a 100 ms floor. A can already be clear. |
| Repeat B while A stays high | No new A, no second count | Rejects reuse of A |
| Follower | Save the new A start while the lead vehicle occupies B. Require at least 100 ms of clear B after a qualified release. | Save the new A start and require a separate B cycle. |

Both use 50 ms input debounce. B must be blocked at qualification. Only Car drives the arch. A qualified B release counts the passage. Raw beam topics can show transitions that disappear during debounce. A change in both dashboard icons on the same refresh does not establish simultaneous pin changes. Both expect LOW when clear and HIGH when blocked at the ESP32.

Car 2026.12.16.1 uses the internal pulldowns shown in the Car drawing. Car 2026.12.16.2 uses plain `INPUT` on both beams to match the working Gate. The two Car versions have identical detector logic. The external circuit must establish both logic levels with the internal pulls disabled. Test steady clear and blocked levels on each input before field use. Improvement in counts alone cannot identify the electrical cause.

Car 2026.12.14.3 departed from the shared policy in Car 2026.12.14.2. It polled levels, reused a held A after a B release and could accept an approach with B already blocked. The December 16 candidate keeps polling and removes those two paths. The 2025 loop and December 14 simulations below are historical references.

### Through-beam sensors and field checks

The December 16 field sheet `Technical Details CC sensors.docx` identifies the Baomain E3F-10DN3 receiver and E3F-10L emitter. [Baomain's listing for this pair](https://baomain.com/products/e3f-10dn3-10l) specifies M18 infrared through-beam operation, 10 m rated range, 10–30 V DC supply and a four-wire receiver with complementary NPN NO and NC outputs rated at 200 mA. Use the manufacturer's 10 m range in place of the sheet's 10–30 cm figure. The listing gives no switching time. The 50 ms debounce and Car's default 950 ms hold are firmware settings.

An [NPN receiver output sinks current](https://www.ia.omron.com/support/faq/answer/43/faq00379/). The selected output and the optocoupler circuit together determine the GPIO level. The sheet gives typical wire colors. The installed output lead and the ESP32-side bias circuit have yet to be verified. Keep the sensor supply on the field side of the optocoupler. With [plain INPUT](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/gpio.html#pinmode), the external circuit must establish stable levels in both states. The Car drawing shows GPIO33 at J3.1 and GPIO32 at J4.1. It flags the common return via J3.2, J4.2 and J13.1 for verification. Its pulldown note describes the earlier Car firmware.

#### Mounting and timing

On December 16 the operator confirmed that both installations put the two emitters on one side of the lane and the two receivers opposite. Both pairs transmit in the same direction at each location.

| Location | A to B along the lane | Beam heights |
| --- | --- | --- |
| Car, Food Collection | 3 ft | Both at the same height |
| Gate, Front Gate | 3 ft | One high and one low. Which is higher remains unconfirmed. |

At a constant 5 mph the same leading edge travels 3 ft in about 409 ms. If Beam A stays blocked for 950 ms, the car travels about 7 ft during that interval. Both beams can therefore be blocked together for about 541 ms before the Car delay expires. The 950 ms setting measures continuous debounced A occupancy. It does not impose a minimum 950 ms A-to-B travel time. At Gate the two heights can intercept different parts of a vehicle, so a speed inferred from the delay alone is approximate.

Vertical separation changes the distance from each optical axis to the other receiver. The actual lane width, beam spread, alignment and receiver acceptance angle are unknown. The 3 ft spacing alone cannot establish interference or justify moving the sensors.

#### Check each beam in isolation

Use an empty, controlled lane outside official counting. Watch live messages at `msb/traffic/CarCounter/Sensors/beamRaw` or `msb/traffic/GateCounter/Sensors/beamRaw`. Cover one receiver lens at a time with an opaque cap. Hold for several seconds, uncover and wait for both to clear before testing the other receiver. Neither isolated test should add a vehicle.

| Condition | Expected `a` | Expected `b` |
| --- | ---: | ---: |
| Both clear | 0 | 0 |
| A receiver covered | 1 | 0 |
| B receiver covered | 0 | 1 |
| Both blocked during a normal passage | 1 | 1 |

A vehicle spanning both beams can produce `1,1` after an ordered `1,0` start. Use `uptimeUs` and `seq` within one boot to check the order. A sync, reconnect, gap or skipped samples can hide an intermediate state. A retained value alone cannot prove stability.

If the receiver is steady when capped, cover only its **emitter** and leave the receiver exposed. A should still read blocked with its emitter covered. If A reads clear or flickers, keep A's emitter covered and briefly shield B's emitter. Repeat to see whether A follows B's light. That would suggest [optical interference between pairs](https://www.ia.omron.com/support/faq/answer/43/faq00422/). Test the other direction separately. This two-emitter check can generate a live count. If a capped receiver's indicator stays steady while the GPIO changes, compare the selected lead, optocoupler output, bias and common return with the working channel. A steady indicator can miss short pulses.

### Separate entrance and exit delays

Drivers can leave faster than they enter. Apply each counter's own value from the full Home Assistant operating settings transaction (ninth field, index 8). Read back `msb/traffic/CarCounter/State/carDetectMs` and `msb/traffic/GateCounter/State/carDetectMs` after a fresh connection. A retained legacy `Config/beamWaitDuration` or `Config/carDetectMS` alone cannot establish the active value.

The 2025 Car reference was 950 ms. December 13 SD settings recorded 925 ms for Car and 750 ms for Gate. Neither number establishes today's live setting. This change leaves the saved settings and HA helpers alone. Gate now measures its delay from A instead of starting a second timer after B arrives. Gate's former 150 ms floor becomes the same 100 ms floor as Car. It does not add 100 ms to the configured delay.

For example, at 3 ft spacing, an A-to-B time of 175 ms corresponds to about 11.7 mph. If A clears at 675 ms and B clears at 850 ms, Gate can accept at 750 ms. The Car candidate rejects at 750 ms. Both reject at 950 ms. A real vehicle that clears B before its deadline can still be missed. Review fast traffic against physical observations before choosing a new setpoint.

The December 13 Gate backup contained 822 consecutive exit numbers in `ExitLog.csv`. Seventeen rows had `AB_Follow_ms` of 204 ms or less. Exit 809 at 20:55:22 had the shortest recorded `TimeToPass_ms` at 991 ms. The old Gate detector could record 150 ms for an earlier B arrival because of its activation floor. These are measurements from accepted passes only. They cannot establish the fastest unrecorded passage or prove that a longer delay would work.

### Source and regression checks

The November 22 [Gate rearm change](https://github.com/Gregovate/MSB-Gate-Counter-2025/commit/5ebf59229d82034a693fbd5068b236354b71da97) could require both beams to clear after counting X. The earlier [2025 Gate loop](https://github.com/Gregovate/MSB-Gate-Counter-2025/blob/4b18fe284591f5f2aa58e3af1269ece75eaae003/src/main.cpp#L2425-L2538) returned to waiting. Retaining Y's actual A time handles a queued approach explicitly. The all-clear rule predates the interrupt capture change.

| Host simulation at 750 ms | 2025 Gate | Gate 2026.12.12.2 | Shared detector |
| --- | ---: | ---: | ---: |
| Two separated vehicles | 2 | 2 | 2 |
| Y at A 300 ms before X releases B, with 400 ms clear on B | 2 | 1 | 2 |
| 100 vehicles in the same continuous queue | 100 | 1 | 100 |
| One uninterrupted A with two B cycles | 2 | 1 | 1 |

The queue case reproduced a failure with zero capture drops. These synthetic results cannot establish how many exits were missed in service. A physical gap filtered by debounce cannot split two cars. A trailer presenting two full A/B sequences can still look like two vehicles.

Run the peer command below and [the device trace test](../tests/test_counter_parity.py) in both repositories. The peer check compares `PassagePolicy.h`, `BeamTimeline.h`, `BeamCapture.h` and `BeamCapture.cpp` byte for byte after normalizing Windows line endings. It also checks the complete raw GPIO publisher in Car's `LivePassage.cpp` against Gate's `VehicleDetector.cpp`. Each test is pinned in its own device manifest and runs the production capture ring and detector with simulated GPIO and persistence callbacks at 500, 750, 925, 950 and 1,000 ms. It checks B-release timestamps, immediate and delayed service, a missed interrupt, fast passages, reverse motion, repeat B pulses, a settings change during a pair and capture overflow.

Car maps A/B to GPIO 33/32. Gate maps A/B to GPIO 32/33. Both read the pair directly when caught up and use interrupts to record edges between reads. Gate keeps its operating INPUT mode and configures the pins before enabling interrupts. Captured levels are reported before debounce. Car keeps `Sensors/beam1State` and `Sensors/beam2State`. Gate keeps `Sensors/beamAState` and `Sensors/beamBState`. Both publish `Sensors/beamRaw` with boot ID, sequence, capture time, levels, source, skipped slots and readbacks. Reconnect synchronizes the current pair. Raw reports can reveal a short transition that did not qualify. They cannot recover an entire unobserved pulse or guarantee MQTT delivery.

### Gate post-link check, December 14

The first Gate 2026.12.14.1 build check still selected a legacy queue layout when the Car display task was absent. That check could report `Cache-unsafe ISR state: tail` after linking. Both counters use the same capture ring. Each reader owns a `tail` field, and the interrupt handler never reads that field. The shared checker now validates the current ring globals, including `oldestWait`, `ringFilled`, `lastPins` and `dropped`, and verifies the pin reader when the compiler emits it separately. A missing symbol and incorrect memory placement produce distinct diagnostics.

Pull the build tools and run a normal PlatformIO build. The ELF depends on the checker so a tool update triggers verification even after a failed post-link step. Require the beam ISR placement pass and a successful build before uploading. The checker update changes no firmware version, device configuration or count data. Host tests exercise the symbol layout and negative cases. Only the ESP32 build verifies placement in the actual target ELF.

## What to compare when debugging

| Responsibility | Active source |
| --- | --- |
| Wi-Fi, broker retry, common connection announcement, firmware and Wi-Fi telemetry | `src/services/NetworkService.cpp` |
| Asynchronous handshake and socket ownership | `src/services/MqttConnection.cpp` |
| Bounded socket I/O and MQTT transport | `include/traffic/MqttSocket.h`, `src/services/MqttTransport.cpp` |
| Device-specific reconnect work | `src/services/CounterMqttSession.cpp`. Both synchronize their GPIO reports. Gate also subscribes to the Car entry total. |
| Ordered reconnect and heartbeat publication, common MQTT and HTTP diagnostics | `src/services/CounterTelemetry.cpp`, `src/services/CounterStatus.cpp`. |
| Saved settings layout | `include/traffic/DeviceBrokerConfig.h`. No private file edits are needed. |

For a paired source change, run the host tests and the peer check from each repository. The check compares active C++ source and headers in `src` and `include/traffic`. New differences fail unless explicitly recorded in `tests/counter_source_roles.json`. That file distinguishes hardware-specific code from modules that still combine shared and device-specific work. Count publishing, scheduling, storage and display adapters still contain such differences. Matching file names alone did not establish parity in the earlier refactor.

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
