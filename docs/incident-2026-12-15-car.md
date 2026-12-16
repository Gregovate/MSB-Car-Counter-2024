# December 15 entrance counts and the December 16 Car candidates

## Decision

Test the Car change before using it for official counts. Leave the working Gate on 2026.12.14.1. Compare the two Car builds below on the same hardware. The timing defect is reproducible. The cause of the visible input changes remains open. The December 14 behavior is documented [here](incident-2026-12-14-car.md).

## Through-beam input comparison

The December 16 field sheet identifies the Baomain E3F-10DN3/E3F-10L infrared pair. The operator confirmed the same sensors, optocouplers and wiring arrangement on both counters. The Car updater and File Manager showed 2026.12.16.2 at 192.168.3.31. The selected receiver output and external GPIO bias circuit still need field verification. See the [manufacturer rating, polarity and interference checks](Shared_Counter_Firmware.md#through-beam-sensors-and-field-checks).

| Car version | Beam A / B | ESP32 mode | Purpose |
| --- | --- | --- | --- |
| [2026.12.16.1](https://github.com/Gregovate/MSB-Car-Counter-2024/tree/9945112323cc687944bbb5ddd6bd98d5f88ba426) | GPIO 33 / 32 | `INPUT_PULLDOWN` | Control with the original internal bias |
| 2026.12.16.2 | GPIO 33 / 32 | `INPUT` | Same detector with both internal pulldowns disabled |

Use a quiet lane outside official counting. Keep the same hardware, alignment and HA settings. Read `msb/traffic/CarCounter/Sensors/beamRaw` on the existing broker. With both paths clear, expect `a=0, b=0`. Cover only A with an opaque target, hold it steady and check for `a=1, b=0`. Clear A, repeat for B and expect `a=0, b=1`. Cover both and expect `a=1, b=1`. Check for stable values during each hold and return to clear. Treat missing sequence numbers, skipped samples and reconnects as incomplete evidence. A retained final reading alone cannot show a brief transition.

If either state floats or chatters with plain `INPUT`, hold that build out of service. Compare the optocoupler output and its bias on the ESP32 side with Gate. If only the pulldown build shows repeat transitions under identical conditions, the input mode is implicated. If both are stable, check the moving-vehicle cases below. Comparing the December 14 release directly with .2 changes the detector as well as the bias and cannot isolate the cause.

## What the records establish

The December 15 Car and Gate logs contain 506 entries and 515 exits. The difference cannot identify individual errors or establish which device caused them. The status snapshots report healthy journals and zero dropped capture events. Car reported one passage debug save failure. Zero drops cannot exclude an input or sampling problem.

Car 2026.12.14.3 started an elapsed timer on A. Once B was high it could qualify after A had already cleared. It could also restart from a high A after counting, and could start with B already blocked. The archived loop comparison rewarded some of those behaviors. An explicit continuous A requirement needs its own tests.

Car debug covers entry 40 onward, starting at 17:09:54 local. The file contains 467 accepts and 54 rejects. All records specify 950 ms. Of those accepts, 23 recorded less than 950 ms on A, down to 264 ms at entry 478. Eleven started with B already high and showed a 1 ms A-to-B reading. Eight of those eleven are also in the short-A group. The 1 ms value can be a polling artifact. These are overlapping flags on old decisions. Do not subtract them from the official total.

At 17:20:37 and 17:20:38, two A-only records show 857 ms and 204 ms. A rejected 187 ms A with B already high followed at 17:20:55. Entry 84 was then accepted with a separate 2,099 ms on A. At 17:23:09 an A-only interval of 719 ms preceded entry 96, which began with B already high and recorded 2,710 ms on A. The sequence can include real vehicles with interrupted beams. Rejecting ambiguous starts or short A intervals can lose real entries. The old summaries lack the individual edges required for a corrected replay.

## Overlap and start order

Both sites have 3 ft of horizontal separation along the lane. Car has equal beam heights. Gate has one high beam and one low beam. The [mounting and timing notes](Shared_Counter_Firmware.md#mounting-and-timing) explain the expected travel time.

All 467 accepted debug records from entries 40 through 506 show some overlap. The median total overlap was 1,452 ms. Joining the December 15 records to `EnterLog.csv` by daily entry number gives a useful example at 19:10:22. Entry 365 recorded A first and B 409 ms later, consistent with 5 mph. A was blocked for 1,677 ms, including 1,268 ms with B also blocked. This is an ordered start with ordinary overlap.

By contrast, entry 96 at 17:23:14 records `A_WITH_B` and 1 ms. All 11 such starts had that value. The old detector could begin tracking while B was already high and record B on the next poll. Those rows cannot establish simultaneous physical transitions or optical interference. Distinguish starts from overlap using live raw edges.

## White car near entry 38

| Entry | Counter time | Total pass | A to B | Since prior count |
| --- | --- | ---: | ---: | ---: |
| 37 | 17:09:31 | 1,171 ms | 576 ms | 10,998 ms |
| 38 | 17:09:34 | 2,549 ms | 205 ms | 2,395 ms |

Relative to the posting of 37, the second A timer began 154 ms earlier. Its B observation followed the posting of 37 by `2395 - 2549 + 205 = 51` ms. This is the only value below 100 ms across the 505 adjacent entry pairs. The next smallest was 237 ms. The calculation measures the interval to the first recorded B observation. It cannot measure a physical B gap. Debug started later. Camera, wall and counter clocks cannot be aligned to the millisecond from the overlays.

The regression uses two **synthetic** examples. Each polls at 1 ms with a 50 ms debounce. A rises at 0, falls at either 820 or 955, rises at 1,017 and clears at 3,100 ms. B is blocked from 576 to 1,170 and from 1,222 to 3,565 ms. Both examples reproduce the old pass times, A-to-B times and time between counts exactly. Neither establishes the actual waveform.

| First A high | 2026.12.14.3 | Both December 16 builds | Reason |
| --- | ---: | ---: | --- |
| 820 ms | 2 | 1 | The first A is short. Only the following independent A and B cycle qualify. |
| 955 ms | 2 | 1 | The first qualifies. B returns after 52 ms, too soon for a second count. |

## Counting rule

- Measure each input's 50 ms debounce from the first observed change. A short fluctuation that never becomes a stable change stays visible in raw telemetry. Polled levels cannot prove electrical continuity between samples.
- Start on a fresh stable A rise with B clear. A simultaneous start or a B-first start cannot qualify. Save the HA delay at the rise. Check `msb/traffic/CarCounter/State/carDetectMs` for the applied value. The default is 950 ms with a 100 ms minimum.
- Require one continuous debounced A interval. A must reach the limit while the ordered B interruption is present. A may fall exactly at the limit if B is already blocked and remains blocked. An earlier stable A drop ends eligibility. Two pieces of A never add together. An early B pulse alone cannot spend an uninterrupted A.
- Turn red at qualification. B release posts one count on the following scan and returns the arch to green. A remaining high cannot start a second count. The stuck-input alarm remains available.
- A new stable A trip while the previous vehicle occupies B keeps its own start time and settings. It needs its own B cycle. After a qualified release, a B return in under 100 ms rejects the new attempt. The boundary is measured between debounced B transitions. This is a candidate threshold derived from the December 15 separation and the existing close-following test. It adds no hold to the first release. Two vehicles with no observed A gap or with too little B separation can merge. Two complete valid sequences can still look like two vehicles.
- The schedule, official log formats, totals, journals, display accounting, raw MQTT topics and HA settings remain in place. With passage debug enabled, records include `startUpMs` and `endUpMs` from the counter's millisecond clock, `followMs` from A to the first B and `bGapMs` from the preceding qualified B release to that B rise. Zero gap means no applicable prior release was available. Use the same boot when comparing with `Sensors/beamRaw` microseconds. An ignored start with no forward A does not open a debug record.

## Verification and field check

The two review branches are named `review/car-continuous-a-20261216`. Gate contains only documentation and test manifest changes. Both repositories pin their own detector tests. Run the following from the Car project with the Gate review checkout beside it.

```powershell
python -B -m unittest discover -s tests
python -B tools/verify_modular.py --peer ../MSB-Gate-Counter-2025
pio run -e az-delivery-devkit-v4
```

[Live task tests](../tests/test_dec13_rearm.py) include the two reconstructions, 1,500 isolated approaches, 949/950/951 ms boundaries, 99/100 ms B separation, a stuck A, timer wrap and a pair with B releases only 400 ms apart. [Pin tests](../tests/test_counter_parity.py) cover congestion and delayed service. [Fallback tests](../tests/test_detector_integration.py) check the decision, lamps and debug file. A host pass does not establish target timing. Build using the normal private headers and ElegantOTAPro installation. Check the target link and ISR placement before considering a firmware update.

Outside official recording, use a controlled stationary test and a known vehicle pair. Confirm the applied delay first.

1. Hold A continuously blocked. Cycle B twice with enough time for qualification. Expect one increment. Clear both beams, then pass normally and verify the next increment.
2. With B held, clear A before 950 ms. Keep B blocked beyond 950 ms before clearing it. Expect zero. For the positive case, keep A blocked past 950 ms with B blocked, then clear A and B. Expect one.
3. Pass two cars at normal spacing, then at representative close spacing. Confirm one red-to-green transition and one increment per car. A must actually clear between the two cars. Check a normal faster car for a short A before relying on this threshold.
4. If an input changes while the optical path is held steady, compare the receiver indicator with the raw input for that same test. A changing indicator points upstream toward optics, the receiver or its supply. A steady indicator with a changing GPIO warrants checking the output, wiring and common return. Car's schematic specifies internal pulldowns and flags the J3.2/J4.2 common through J13.1 for verification. [ESP32 input modes](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/gpio.html#pinmode) explain the bias difference. Do not infer the cause from an icon alone.

If an ordinary vehicle fails or a controlled test repeats a count, hold the candidate out of production. The previous Car source is commit `118391d635e4bea25f1be769874bd58dcbeaee0b`. Preserve existing counters, storage and settings during any firmware rollback.
