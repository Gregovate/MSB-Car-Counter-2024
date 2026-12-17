# December 16 entrance misses during queued traffic

The entrance arch stayed green through four reported passages. The fifth case had a single short red interval and one increment across two vehicles. The first place to investigate is the input and qualification path that drives the arch. A problem confined to the displayed total would leave the red feedback unexplained.

This is an offline analysis. No counting rule, threshold, sensor mode, firmware version or production count was changed.

## What the screen shows

The markers refer to the displayed entrance total. Times are elapsed from the start of each 30 fps recording. The intervals describe the **text indicators**. The camera, total, icons and beam text update separately. The timing boxes retain the previous accepted passage through a miss.

| Marker | Recording and elapsed time | Entrance observations | Offline counts using Car / Gate |
| --- | --- | --- | --- |
| 54 | Early 04:58.87–05:03.43 | A for 0.57 s, both clear for 0.07 s, then B. A returns during B for 2.17 s. B clears for 0.30 s and returns. Green throughout. | 0 / 1 |
| 81 | Later 02:07.73–02:10.60 | A shows clear for one frame, then returns before B. The vehicle leaves without red or an increment. | 1 / 1 |
| 85 | Later 02:55.60–03:12.90 | A stays displayed for 10.97 s. B shows for 0.23 s, clears for 0.63 s and returns. Red appears only at 03:02.30–03:02.60. The total changes from 84 to 85. The white van leaves with no second red or increment. | 1 / 1 across the pair |
| 87 | Later 03:44.80–03:46.93 | Dark van. A alone, both, B alone, clear. A appears continuous for 1.77 s. B starts 0.60 s after A. Green throughout. Both clear for 4.97 s before and 4.10 s after. | 1 / 1 |
| 90 | Later 04:25.33–04:29.57 | A for 0.33 s, then a one-frame return. B appears before the next sustained A. A returns 1.00 s after B and lasts 1.03 s. Green throughout. | 0 / 0 |

The next entrance increments occurred at early 05:21.77 and later 02:28.50, 03:27.03, 03:56.73 and 04:37.00 respectively. At 87 the long clear intervals contradict an explanation that requires the next vehicle to have already reached A. At 85 the recording cannot assign each B edge to a specific vehicle. A continuous label across two vehicles does not establish physical overlap.

## Cross-checks

| Source | Complete windows | Visible increments | Red intervals | Car replay | Gate replay |
| --- | ---: | ---: | ---: | ---: | ---: |
| Early entrance | 26 | 25 | 25 | 25 | 26 |
| Later entrance | 23 | 20 | 20 | 22 | 22 |
| Later exit | 20 | 20 | — | 20 | 20 |

The two real lanes have different traffic. Each replay column applies one detector to the **same row of inputs**. A window groups activity separated by more than one second of both-clear for reporting only. A window can contain two vehicles or several interruptions. The final incomplete exit approach is excluded. The early exit total resets during that clip and is excluded.

The entrance shows repeated changes on successful passages too, including later 00:37.17 and 04:15.33. Gate A briefly shows clear for one frame at later 04:23.23 and briefly returns near release at 04:26.23. That exit was counted. Visible flicker alone does not establish that the detector saw a stable change. On the counted approach after 81 the arch is green again at 02:27.73 while the total first shows 82 at 02:28.50.

## What recurred in three opening rushes

* The [December 14 replay near 63](incident-2026-12-14-car.md) also showed two B cycles without a visible stable A gap. The earlier detector used A once. The next release allowed a second count. The December 16 white van sequence at 84–85 exposes that same tradeoff.
* On [December 15](incident-2026-12-15-car.md), the controller recorded two separate A-only intervals of 857 and 204 ms at 17:20:37–38. In the second recording, B remains displayed with A clear at 03:10 and 03:25 while the total stays at 83. The controller subsequently accepted 84. Neither short A interval satisfied a continuous 950 ms hold.
* At 17:21:41 and 17:23:09 on December 15 the controller ended A-only attempts of 1,324 and 719 ms. In each case the next attempt began with B high and was accepted. The recording around 04:13 and 05:41 shows A, then B with A clear, then both. The pass times on screen match entries 88 and 96 (2,365 and 3,455 ms). The interruptions predate the December 16 change. Their physical cause remains unknown.

On December 16 both labels were clear for **7.23, 10.83, 4.97 and 6.73 seconds** before the missed windows at 54, 81, 87 and 90 respectively. Fourteen successful windows had shorter preceding gaps than all four misses. These gaps come from the last clear frame transition to the next onset within each clip. The first window of each clip has no preceding measurement. A short gap between cars cannot by itself explain these misses.

## Same December 16 inputs, different Car rules

Each column below uses the same 1 ms scan, 50 ms debounce and 950 ms setting. The two experimental rows change only the start condition in Waiting. All entries are simulated counts. The rightmost two columns use synthetic controls with known expected outcomes.

| Car rule | 54 | 81 | 84–85 pair | 87 | 90 | B first, expect 0 | One vehicle with split B, expect 1 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2026.12.16.2 | 0 | 1 | 1 | 1 | 0 | 0 | 1 |
| Allow fresh A to start while B is high | 1 | 1 | 1 | 1 | 1 | 1 | 1 |
| Allow held A to start again with B clear | 1 | 1 | 2 | 1 | 0 | 0 | 2 |
| 2026.12.14.3 | 1 | 1 | 2 | 1 | 1 | 1 | 2 |

Swapping the two versions' CarPins filters while holding each detector fixed changed no counts across the 49 entrance windows at a uniform 1 ms scan. This test excludes scheduling stalls and electrical bias. The two start checks account for all three changes in the replay. Removing either check creates a known false count. The older detector also counted a synthetic 949 ms A interruption.

The next recovery test should retain the evidence that A came first across an interruption while restarting the entire A hold. It must reject an actual B-first pass. Treat the held-A pair separately. Two B pulses alone can also come from one vehicle. Neither version reproduces the misses at 81 and 87.

## Why the policies differ

* Both builds use plain GPIO INPUT with active-high detection. The source comparison found no pull-down or inversion difference in these versions. Physical signal integrity cannot be measured from the display.
* Car 2026.12.16.2 polls the GPIO levels in [LivePassage.cpp](../src/services/LivePassage.cpp). It separately publishes raw captured beam samples over MQTT. The displayed levels cannot serve as a trace of the debounced decisions.
* In [CarDetector](../include/traffic/LivePassage.h), a fresh start needs A with B clear. At 54 and 90 the simulated first approach ends as A_ONLY. With B already occupied the later sustained A cannot start that approach. At 85 the first qualified B release spends A. A second B pulse alone cannot count again. Counting every B release would reintroduce double counts.
* Gate 2026.12.14.1 uses the captured timeline and [PassagePolicy](../include/traffic/PassagePolicy.h). It can resume a recently cleared A approach within 100 ms when A subsequently returns during B. Its qualification timer can span a break in A. Transplanting that behavior would violate the continuous-A requirement and still leave the 90 case.
* At 81 and 87 the replay predicts an acceptance despite the missing red feedback. The 33 ms displayed interruption at 81 is below the simulated 50 ms debounce. At 87 the displayed overlap alone lasts 1.17 s. Neither replay identifies the actual cause of those two misses.

## Reproduce the comparison

The [host replay](../tests/replay_dec16_dashboard.cpp) stores frame indices only. It uses the Car headers at 14ce031 and the copies of BeamTimeline.h and PassagePolicy.h checked byte-for-byte against Gate a9dab42. Run from the Car checkout with a C++17 host compiler. The output is a comparison, so a mismatch with a screen observation is meaningful.

```sh
c++ -std=c++17 -Wall -Wextra -Werror -Iinclude tests/replay_dec16_dashboard.cpp -o /tmp/msb-dec16-replay
/tmp/msb-dec16-replay
```

The five synthetic controls check B first, a split B during a single held A, 949 and 950 ms A intervals, and two independent passages. An incorrect control count returns a failing exit status. For the historical comparison, put the archived header first on the host compiler's include path. The old detector fails three controls as expected.

```sh
(
    set -e
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    mkdir "$work/traffic"
    git show 118391d:include/traffic/LivePassage.h > "$work/traffic/LivePassage.h"
    c++ -std=c++17 -Wall -Wextra -Werror -I"$work" -Iinclude tests/replay_dec16_dashboard.cpp -o "$work/old"
    "$work/old"
)
```

For each clip, begin clear, advance in 1 ms steps, feed each label change at its rounded frame time, and keep both detector states between windows. Use the real CarPins and BeamTimeline filters at 50 ms with a 100 ms minimum. Apply 950 ms to both algorithms to isolate policy differences. Repeating at 500 and 100 ms gave the same count outcomes. This does not establish the live setting at any particular instant. The model excludes task scheduling, camera delay, network buffering, accounting and storage.

## Evidence needed for a safe repair

Use the controller's own decision timeline. A historical capture of Sensors/beamRaw, if available, can establish the order of captured edges using bootId, seq, uptimeUs, source and skippedSlots. Its latest retained value cannot reconstruct prior traffic. Passage debug was off on the recorded entrance display. Even with it enabled, an ignored start while the detector stays in Waiting can have no completed passage record.

For missing evidence, retain a bounded trace of stable A/B changes, the current A start and hold setting, previous and next phase, ignored-start reason, qualification, B release and count disposition on the device clock. The foreground already receives the stable levels and phase in each Scan. Keep network and SD work out of the pin task. Preserve the separate raw timestamps for comparison.

Require an independent continuous 950 ms A interval, forward direction and a distinct B cycle per count. Test reverse, short A, held A with repeated B, true close followers and prolonged stops. Keep the current Gate behavior as a control. Do not add to official totals from the screen observations.
