# Car Counter rearming on December 13, 2026

## What the original Car code did

The archived [25.12.03.2 source](https://github.com/Gregovate/MSB-Car-Counter-2024/blob/5a01aec573f2b08c6cc3f36995af3aedd42e56c9/src/main.cpp#L352) set `waitDuration` to **950 ms**. The [MQTT assignment](https://github.com/Gregovate/MSB-Car-Counter-2024/blob/5a01aec573f2b08c6cc3f36995af3aedd42e56c9/src/main.cpp#L2598-L2610) was commented out. The two comparisons used the same elapsed time from A. The 100 ms minimum was already satisfied at 950 ms. The 50 ms input debounce was separate.

The [original loop](https://github.com/Gregovate/MSB-Car-Counter-2024/blob/5a01aec573f2b08c6cc3f36995af3aedd42e56c9/src/main.cpp#L2889-L3077) read both pins and published debounced changes. A high in WAITING_FOR_CAR started timing. If both cleared before qualification the approach ended. With B high at or after the deadline the arch went red, even if A had cleared. A qualified B clear selected CAR_DETECTED. The next loop counted and turned green. On returning to WAITING_FOR_CAR the loop tested the current A level. It had no saved start time for another A activation during the first car's B block.

An offline check ran that function once per millisecond with simulated digital inputs, the original debounce and no I/O delays. A first blocked at 100 ms. B blocked at 300 ms, cleared at 1,600 ms, blocked again at 1,800 ms and cleared at 3,500 ms. In one trial A cleared at 1,150 ms and blocked again at 1,300 ms. In the other it stayed blocked. Both trials released A at 3,200 ms. Both counted at 1,651 and 3,551 ms. The second timer began at 1,652 ms in both cases. Moving the second B release to 2,450 ms left one count. These exact loop times apply only to this simulation.

## Car 2026.12.14.2

The refactor waited for both beams to clear after a counted B release. This suppressed a following car when A had cleared and the next car had already blocked it. The correction gives each vehicle its own A start time. It also checks the physical pins directly and reports observed changes before debounce. The tests demonstrate the counting defect. The old telemetry cannot establish the electrical cause of each December 13 miss.

| Debounced input | Action |
|---|---|
| X blocks A | Start X's timer with the current configured delay. |
| X blocks B and the elapsed time from A satisfies both limits | Qualify and turn red. A can already be clear. No simultaneous hold is required. |
| A clears while X still blocks B | Keep X's red arch. A is available for another vehicle. |
| Y blocks A and waits while X occupies B | Save Y's A timestamp and settings. Keep X's B and count separate. |
| X clears B | Count X once, show green, retain Y's original A time if Y is still at A. |
| Y blocks B | Turn red once Y's A timer has matured. Time spent waiting on A counts toward the delay. |
| Y clears B after qualification | Count Y once and return to green. |
| A stays continuously blocked across two B cycles | Count the first qualified passage once. A must clear and block again before another count is possible. |

A alone cannot count. The existing filter accepts a changed level after more than 50 ms. A shorter gap at either beam may be invisible to the detector. A queued approach is discarded if it clears A before the preceding B release. A premature B release on the original A retains that approach. Time to pass remains diagnostic. A later settings change cannot shorten or extend a timer already started.

This differs from 2025 in two cases. When A never clears, 2025 could count two B cycles against the same A. When A clears and Y arrives early, 2025 would start Y's clock only after finishing X. This release uses the actual debounced A activation for Y. Home Assistant's full operating settings still select the delay. The individual legacy timing topic does not control it.

Both readers run the same [policy](../include/traffic/PassagePolicy.h). The live reader controls the arch and OLED. The accounting reader uses the qualified B-release time even after a delay. Passage Debug identifies a following vehicle with `A_RETRIGGER_THEN_B` and zero prior both-clear time. `A_ALREADY_USED` identifies a continuing A level after a count. Those labels describe observed signals.

The firmware retains interrupt capture for stalls. Whenever either reader catches up it also reads the GPIO register directly. A difference enters the common queue once at observation time and receives normal debounce. Startup and loss recovery still require a known clear lane. Reverse and simultaneous-start handling, split-approach recognition, storage, resets and show windows are retained. Gate remains unchanged.

### What the comparison proves

The local comparison supplied the archived Home Assistant levels to both policies as already filtered input, with 1 ms scans and equal-time reports kept in file order. The 2025 comparison uses the B release that enters CAR_DETECTED. The count callback follows on the next scan. The 925 ms comparison uses Sunday's saved setting in both versions. The 950 ms comparison uses the historical delay in both.

| Check | 2025 source | Car 2026.12.14.2 |
|---|---:|---:|
| Reported-state decisions at 925 ms | 867 | 772 |
| Reported-state decisions at 950 ms | 867 | 772 |
| Decisions in 46 video intervals containing 97 vehicles, at either delay | 100 | 49 |
| Exact matches in the 46 intervals | 43 | 2 |
| Stopped sedan after entry 192 | 2 | 1 |
| Pickup with trailer at entry 405 | 2 | 2 |

The 2025 replay contained all 51 additional B cycles in the selected intervals plus extra counts after SD entries 104, 195 and 545. The new replay identified three additional releases after 321 and 664. In 41 of the 46 intervals the archived input showed only one A activation across multiple vehicles. With that input a fresh A rule cannot recover all the missing entries. The raw readback path cannot be tested using historical reporting alone. The white crossover after 766 still lacks a second reported A. The pickup and trailer at 405 produced separate activations on both beams, indistinguishable from two vehicles under this rule. No extra speed or trailer filter was added. Use the video to assess attendance. Neither replay is a replacement count.

## Confirmed behavior in 2026.12.12.2

The operator's normal forward test breaks A, breaks B, clears A and clears B. The red arch should stay on through A release. A qualified passage should count once when B clears and return to green. Time to pass is for reporting.

Car 2026.12.12.2 (`e43a3f2`) can show green before it is ready for another vehicle. [PassagePolicy](../include/traffic/PassagePolicy.h) accepts the first qualified B release even if A is still blocked. The completed passage waits for both beams to clear. [LivePassage](../src/services/LivePassage.cpp) turns green on acceptance and excludes completed passages from the blocked alarm. If B breaks again while waiting, both inputs can report blocked with the arch green. This can occur with all input changes delivered.

## Comparing the camera and the entry log

Review the D4 camera clock in Central Standard Time on December 13. The recorder splits an export into multiple MP4 files, sometimes with identical export times in the name. Preserve each passage across these boundaries. Check the expected 59 seconds of overlap at the boundaries of successive half-hour exports against the camera clock and the same vehicles. Count each crossing once. Never trim 59 seconds from every MP4.

For the 17:00:00 to 17:30:59 export, part (18) ended at 17:17:11 and part (19) began at 17:17:12. Part (20) begins at 17:19:39. Parts (6), (7) and (8) repeat footage in (18), (19) and (20) respectively. Matching file sizes and sampled frames establish repeated footage here. Filenames alone cannot establish the order.

| Camera time near the following vehicle | SD entry before it | Next SD entry | Video finding |
|---|---|---|---|
| 17:17:12–18 | 88 at 17:17:06 | 89 at 17:18:15 | A boxy SUV followed the dark SUV across parts (18) and (19). No separate entry. |
| 17:21:29–33 | 104 at 17:21:23 | 105 at 17:21:39 | Two pickups in succession. The second had no separate entry. |
| 17:21:57–17:22:01 | 107 at 17:21:53 | 108 at 17:22:07 | A second crossover went through on green without a separate entry. |
| 17:29:57–17:30:02 | 138 at 17:29:51 | 139 at 17:30:10 | A light SUV followed a pickup across the half-hour boundary. Count it only once. |
| 17:31:25–35 | 144 at 17:31:18 | 145 at 17:31:51 | A dark SUV followed the white crossover. A light vehicle came next. |
| 17:40:02–11 | 184 at 17:39:55 | 185 at 17:40:18 | A dark SUV followed the sedan. A separate light vehicle came next. |
| 17:42:13–17 | 192 at 17:42:03 | 193 at 17:42:21 | The same stopped sedan advanced again. A new count here would be wrong. |
| 17:43:22–30 | 195 at 17:43:13 | 196 at 17:43:38 | Dark SUV following a sedan had no separate entry. |
| 17:51:54–17:52:06 | 240 at 17:51:44 | 241 at 17:52:11 | A dark pickup followed the silver sedan before the next vehicle. |
| 17:58:49–17:58:57 | 273 at 17:58:43 | 274 at 17:59:00 | A white crossover followed a dark sedan. The next accepted vehicle was dark. |
| 18:00:18–18:00:22 | 280 at 18:00:12 | 281 at 18:00:28 | A dark crossover followed a dark SUV. A white SUV came next. |
| 18:02:29–18:02:39 | 293 at 18:02:21 | 294 at 18:02:47 | A second dark SUV moved through on green. A different vehicle followed under red. |
| 18:04:12–18:04:24 | 302 at 18:04:06 | 303 at 18:04:35 | A dark SUV followed a gray SUV and waited beyond the arch. A dark pickup came next. |
| 18:07:02–18:07:22 | 314 at 18:06:59 | 315 at 18:07:26 | A white SUV followed a dark SUV and paused past the arch. A separate vehicle followed. |
| 18:07:50–18:07:55 | 317 at 18:07:42 | 318 at 18:08:07 | A dark pickup followed a gray crossover. The next pickup was white. |
| 18:08:47–18:08:52 | 321 at 18:08:38 | 322 at 18:09:03 | A dark crossover followed a pickup. A separate light vehicle stopped under the arch. |
| 18:09:17–18:09:25 | 323 at 18:09:11 | 324 at 18:09:29 | A white SUV followed a dark crossover. A different vehicle entered under red. |
| 18:19:16–18:19:31 | 370 at 18:19:13 | 371 at 18:19:40 | A second light SUV followed a white SUV. Both are visible beyond the arch before the next dark vehicle. |
| 18:32:03–18:32:18 | 425 at 18:32:00 | 426 at 18:32:25 | A dark SUV passed between the dark sedan and the next light sedan. |
| 18:34:10–18:34:18 | 434 at 18:34:04 | 435 at 18:34:23 | A white SUV followed the orange SUV. A light pickup came next. |
| 18:45:50–18:46:00 | 489 at 18:45:42 | 490 at 18:46:05 | A boxy vehicle passed between the crossover and the next dark vehicle. |
| 18:48:02–18:48:17 | 499 at 18:47:54 | 500 at 18:48:22 | A reddish crossover followed the dark SUV. A separate pickup followed under red. |
| 18:48:49–18:49:09 | 502 at 18:48:45 | 503 at 18:49:14 | Two misses. The sedan continues across the split. An SUV crosses at 18:48:53–57, then a different SUV at 18:49:01–05. The next vehicle reaches the red arch at 18:49:13. |
| 18:50:43–18:50:51 | 509 at 18:50:33 | 510 at 18:50:53 | A gray crossover followed the minivan. A dark sedan then passed under red. |
| 18:53:49–18:53:56 | 517 at 18:53:18 | 518 at 18:53:59 | After a long clear stretch a red crossover crossed the arch. A blue pickup followed at #518. |
| 19:00:43–19:00:50 | 545 at 19:00:38 | 546 at 19:00:53 | A gray sedan crossed between a dark SUV and a white vehicle. |
| 19:03:42–19:03:49 | 556 at 19:03:36 | 557 at 19:03:51 | A dark vehicle passed between the white crossover and the next light vehicle. |
| 19:04:26–19:04:41 | 561 at 19:04:19 | 562 at 19:04:45 | Two misses. A dark SUV crossed around 19:04:29, then a pickup around 19:04:37. The next recorded vehicle was light colored. |
| 19:07:56–19:08:03 | 572 at 19:07:53 | 573 at 19:08:10 | A dark crossover followed a dark van, then the arch stood empty before the next light vehicle. |
| 19:10:11–19:10:17 | 580 at 19:10:03 | 581 at 19:10:55 | A second dark vehicle passed. The lane was then clear before a white pickup crossed at #581. |
| 19:24:11–19:24:18 | 619 at 19:23:42 | 620 at 19:25:06 | A dark vehicle crossed on green after an empty interval. A white pickup followed at #620. |
| 19:28:50–19:28:57 | 628 at 19:28:43 | 629 at 19:29:10 | A silver SUV followed a white crossover. Another vehicle came through after the lane cleared. |
| 19:29:25–19:29:39 | 630 at 19:29:16 | 631 at 19:29:56 | Two misses. A dark pickup crossed, then a white SUV. The next dark car entered after a clear interval. |
| 19:32:45–19:32:54 | 639 at 19:32:36 | 640 at 19:33:42 | A dark pickup passed after a light pickup. The next car arrived almost a minute later. |
| 19:35:17–19:35:25 | 644 at 19:35:08 | 645 at 19:35:58 | A light crossover passed after a white van. The next dark car arrived after a clear interval. |
| 19:36:17–19:36:23 | 646 at 19:36:14 | 647 at 19:36:27 | A dark SUV followed the dark car. A white SUV passed under red next. |
| 19:37:52–19:37:59 | 650 at 19:37:36 | 651 at 19:38:19 | A dark truck passed on green after the previous crossover had gone. A second truck followed after a clear interval. |
| 19:40:34–19:40:57 | 655 at 19:39:58 | 656 at 19:41:02 | Two misses. A white SUV passed, then a gray SUV. A white pickup received #656. |
| 19:45:21–19:45:43 | 664 at 19:45:16 | 665 at 19:46:02 | Two misses. A dark vehicle followed the reddish SUV and a light minivan crossed at 19:45:37. A distinct vehicle received #665. |
| 19:49:24–19:49:30 | 669 at 19:49:20 | 670 at 19:49:36 | A second dark vehicle followed the first. A light vehicle came next. |
| 19:49:46–19:49:54 | 670 at 19:49:36 | 671 at 19:49:57 | A dark pickup went through between two light vehicles. |
| 19:50:10–19:50:18 | 671 at 19:49:57 | 672 at 19:51:06 | A dark crossover followed the light SUV, then the lane cleared well before #672. |
| 20:13:18–20:13:24 | 713 at 20:12:25 | 714 at 20:13:26 | A gray crossover passed after a clear stretch. A light car followed close behind. |
| 20:15:49–20:15:57 | 717 at 20:15:45 | 718 at 20:16:05 | A dark crossover followed the dark car. The lane cleared again before #718. |
| 20:16:28–20:16:34 | 720 at 20:16:25 | 721 at 20:17:05 | A white SUV followed a dark car on green. A blue car came through after the lane cleared. |
| 20:22:36–20:22:43 | 733 at 20:22:30 | 734 at 20:22:48 | A dark car followed the crossover. A separate light vehicle followed under red. |
| 20:53:33–36 | 766 at 20:53:27 | 767 at 20:55:31 | White crossover following a dark vehicle had no separate entry. |

Part (20) alone shows six vehicles passing from approximately 17:21:13 through 17:22:04. The SD log has four entries in that interval, numbers 104 through 107. The adjacent SD entries are at 17:21:08 and 17:22:07. This comparison does not depend on the Gate total or stitching video together.

### Selecting footage for review

The December 13 recorder backup ending at 21:21:10 CST contains both days of beam and count history and the SD entry log. For each recorded increment from 16:59 through just before 21:10, match its number to the dated SD row. Require A to report blocked at the increment with a subsequent recorded clear. Look for B going from clear to blocked again after the increment and before that A clear or the next increment, whichever comes first. Require B to have been clear for at least three seconds beginning inside the same reported A block. This interval is a video search filter only. Group multiple hits under the same entry.

| Date | SD entries | Entries selected | Repeat B events selected |
|---|---:|---:|---:|
| Dec 12 | 1,056 | 0 | 0 |
| Dec 13 | 769 | 47 | 51 |

The selected events include visible misses and the stopped sedan control. They cannot be used as an attendance correction. Shorter gaps and events absent from the published history can escape this search. The camera overlay, SD event time and recorder receipt time have different precision and can differ by a second or more. Confirm direction, vehicle identity and the adjacent accepted passages before attributing a miss.

### Distinguishing the saved count from guest attendance

All 769 show entries match the recorder sequence. D4 shows 51 extra vehicles in 46 of the 47 selected intervals. Five intervals each contain two misses, following numbers 502, 561, 630, 655 and 664. Extending the review after 664 to the next logged vehicle revealed a second miss outside the initial search window. The additional B block began at 19:45:35.881 after a brief reported A clear. Entry 192 was one stopped sedan. A separate shorter gap after 405 was a pickup towing a trailer. No extra vehicle is assigned to either control.

Entry 769 at 21:09:36 was a pedestrian. The D4 closing recording shows someone crossing and returning, with no vehicle at either B pulse. Preserve the row in the SD log and exclude it from the reconstructed vehicle count. Live entries 770 at 21:13:43 and 771 at 21:20:00 were outside the show report.

| Hour starting (CST) | Recorded | Vehicle adjustment | Working vehicles |
|---|---:|---:|---:|
| 17:00 | 278 | +9 | 287 |
| 18:00 | 262 | +16 | 278 |
| 19:00 | 145 | +21 | 166 |
| 20:00 | 83 | +5 | 88 |
| 21:00 | 1 | −1 | 0 |
| Total | 769 | +50 | 819 |

This is a targeted video reconstruction. Unflagged passages, vehicles with no reported edges, and guest eligibility still need independent verification before a change to official attendance.

The first negative reported balance after Gate reset was at 19:41:53.900. It remained negative from 19:50:13.913 through the backup. The operator's guest-empty checkpoint at 21:18:32 had 770 live entries and 822 live exits. The counters have different recording windows. Do not infer missed entries by subtraction.

## What the recorder can establish

| Version | How Car reads A and B | What the MQTT beam topics report |
|---|---|---|
| [25.12.03.2](https://github.com/Gregovate/MSB-Car-Counter-2024/blob/5a01aec573f2b08c6cc3f36995af3aedd42e56c9/src/main.cpp#L2889-L2922) | Read both pins on every call to `detectCar()`. | Publish a change when each pin passes debounce. |
| [2026.12.12.2](https://github.com/Gregovate/MSB-Car-Counter-2024/blob/e43a3f27820c5096ca3083a7d09be91cb45b3d67/src/services/BeamCapture.cpp#L46-L53) | Sample the GPIO register on interrupts and replay queued samples through debounce. When caught up, advance time on the saved levels. | [The foreground reads the latest debounced pair](https://github.com/Gregovate/MSB-Car-Counter-2024/blob/e43a3f27820c5096ca3083a7d09be91cb45b3d67/src/services/LivePassage.cpp#L190-L206). An intermediate clear followed by a new block can disappear. |
| [2026.12.14.2](../src/services/BeamCapture.cpp) | Capture interrupts and read the pins again on every caught-up pass of the live and accounting readers. | Report captured GPIO changes in order before debounce. Use the companion sequence and capture time to audit the pair. |

There are two distinct failure paths. A missing report can make the history look continuously blocked even when Car counted both vehicles. A missing input to the detector can prevent the next count. Zero queue drops does not distinguish those cases.

BeamStatesCarCounter-26-12-13-Show.csv (SHA-256 `7eb94e76e9a3826426a89ca084e73dd080db90df6340e9de7cbfb07ea455251a`) contained two initial states and 3,581 changes. All 1,695 changes of A and 1,886 changes of B matched the archived binary sensors in order and value within 2 ms. Both series derive from the same MQTT reports.

In 2026.12.12.2 the interrupt handler samples both pins. The RAM queue feeds a filter requiring over 50 ms of stability. Car then publishes the most recent filtered state. The log can omit an intermediate clear even if the detector processed it. Replaying the numeric CSV in receipt order through the 2026.12.12.2 passage policy at 925 ms gave 768 acceptances. For example, #682 measured 929 ms on the SD card. The HA interval from 19:58:44.392 to 19:58:45.317 was exactly 925 ms, below the strict B-release acceptance boundary in this case.

For the white crossover, A reported blocked from 20:53:25.793 until 20:55:07.922. B reported two blocks, 20:53:26.036–27.463 and 20:53:33.751–34.896. The 2026.12.12.2 replay counts only the first. Later A reported a 126.489 s block alone from 21:04:16.578 to 21:06:23.067. No vehicle is visible at the onset or in the sampled frames during that interval.

For the pedestrian, B reported clear 890 ms after the first A block, then broke again 36.346 s after the first A block. The 925 ms policy kept the first approach and counted the second B release in replay. The original SD row has a 549 ms A-to-B time and 36.549 s total passage time. Recorded times are consistent with that mechanism. An exact raw trace was unavailable.

## Remaining uncertainty

At 17:43 the roughly 180 ms recorded B clear at 17:43:14.089–14.269 occurred during the sedan's passage. B later reported clear from 17:43:17.086 until 17:43:22.010, about 4.92 seconds, before the following SUV. At 20:53 the reported B gap was about 6.29 seconds before the white crossover. The recorder had no intervening A clear. These are report intervals. Neither gives a direct measurement of vehicle spacing or the electrical signal.

In 2026.12.12.2 the two readers used the same interrupt samples. The capture service advanced saved levels when the queue was empty. A missed final A release can therefore leave a stale software value even when the pin has cleared. The next interrupt samples both pins. One missed release does not establish why A was reported blocked for the whole 102 seconds. A later successful manual check does not resolve that question.

## Offline controls

Run `python tests/test_dec13_rearm.py` with g++ on the path. The [host test](../tests/test_dec13_rearm.py) uses the original capture and live sources with simulated pins, lamps, MQTT and count callbacks. It cannot test electrical behavior or actual interrupt scheduling.

With the installed reporting code from 2026.12.12.2, the following controls gave the results below. Holding the approximate 20:53 B timing fixed, the test moves A release from 500 ms before to 500 ms after B release in 1 ms steps. Each pair has more than five seconds of both inputs clear. The pauses are injected test conditions.

| Processing schedule | Two accepted | A clear missing from intermediate MQTT updates |
|---|---:|---:|
| Both readers serviced every millisecond | 1,001 | 0 |
| Foreground paused for 6.7 seconds | 1,001 | 1,001 |
| Both readers paused for 6.7 seconds | 1,001 | 1,001 |
| Both readers paused for 3.869 seconds | 1,001 | 0 |

In 2026.12.12.2, omitting only the first A release notification after B cleared produced one count and zero reported queue drops. Sampling the actual clear levels again during the gap restored two. This reproduces one possible failure path.

In 2026.12.14.2 all 4,004 simulated pairs counted twice and both A clears reached the simulated publisher. The missed-release trial also counted both cars. A second trial withheld all interrupts and MQTT while the live reader polled both pins. The arch and display followed both vehicles with accounting paused, then accounting caught up without repeating the lamps. Stable B gaps of 51, 180 and 5,000 ms separated two qualifying passages. Gaps of 12 and 50 ms were filtered out. The policy counted 100 successive vehicles without an all-clear between them at 500, 925 and 950 ms. A stopped pair with both A interrupts suppressed during the handoff counted twice at all three delays. The arch stayed red for X and switched to green at X's B release. Y qualified immediately on its later B block after waiting on A. Tests also cover an A-only timeout, reverse travel, delayed settings, wraparound and exact qualification boundaries.

## Comparison with December 12

Both settings files on each SD card agree on the December 13 detection setting, 925 ms at Car and 750 ms at Gate. On December 12, the requested Car setting changed from 300 to 925 ms at 19:11:31 and Gate from 800 to 750 ms at 20:21:44. The recorder shows the Gate value active at 20:22:14. It lacks an independent Sunday Car readback. Lane 2 was switched on from 16:16:45 to 20:43:56 on Saturday and stayed off on Sunday. None of those differences alone establishes the cause.

## Raw beam reporting included from the local 2026.12.14.1 candidate

The existing retained topics `msb/traffic/CarCounter/Sensors/beam1State` and `msb/traffic/CarCounter/Sensors/beam2State` now report the GPIO sample for A (33) and B (32). Payload 1 means high and 0 means low. Both rising and falling changes go through an independent MQTT cursor on the existing 2,048-slot capture ring. Reading this cursor never consumes a display or accounting event. The reporting-only candidate left the original detector unchanged. The 2026.12.14.2 changes above also apply to this release.

The foreground processes at most one raw sample per call after detector service. It only sends changed numeric levels, except when synchronizing the pair. A failed write retains the current sample and the set of writes still required. A new connection always starts with a fresh direct read. The reporter discards old offline slots to prevent stale changes from driving the live tiles. The fallback without the live arch task uses the same reporter.

The companion retained topic `msb/traffic/CarCounter/Sensors/beamRaw` carries one JSON record for the sampled pair. Capture this topic continuously for an audit. A newly subscribed client receives only the latest retained record. The numeric topics and companion record are separate MQTT messages. A successful QoS 0 socket write cannot guarantee delivery to the recorder.

| Field | Interpretation |
|---|---|
| bootId, seq | Random stream identifier per boot and increasing sample number. Compare successive records within the same boot. A jump indicates a missing record or unfinished send. |
| uptimeUs | Microseconds since ESP32 startup at capture or direct read. Use differences within the same boot for timing. |
| a, b | Both pin levels in one sample. A simultaneous change has one sequence number. |
| source | `edge` for a captured change, `sync` for connection, `gap` for a discarded backlog or ambiguous clock, `readback` for a direct read that differed after the cursor caught up. |
| skippedSlots | Cumulative capture slots discarded on sync or gap. A slot can be a setting update or duplicate sample. This is not a count of lost vehicles. |
| readbacks | Cumulative published changes from direct reads. The sampled time records when the firmware noticed a difference. It cannot recover the original transition time. |

A gap means the trace cannot be treated as complete. Pulses that start and finish between samples with no captured interrupt may be invisible. A changed pin read enters the common history and passes through normal debounce and qualification. A readback alone never forces an acceptance. The absolute times of the HA export still represent receipt times. Retain the new sequence and capture time for future investigations.

### Host checks

Run `python -m unittest discover -s tests` and `python tools/verify_modular.py` from the Car checkout. [Raw MQTT tests](../tests/test_raw_beam_reporting.py) exercise both levels of a 12 ms pulse, a boot with A high, idle GPIO readback, simultaneous changes, delayed processing, partial writes, reconnect, ring overrun, setting records and the 32-bit capture clock wrap. The pre-change intermediate-clear losses shown in the table above fall to zero across all four host schedules with raw reporting. The lamp and count behavior in those tests is unchanged. Test an ESP32 with the production build and an independent input trace before claiming that no physical changes are missed.

For the optional full reporting replay run `python tests/replay_dec13_beam_csv.py "path/to/BeamStatesCarCounter-26-12-13-Show.csv"`. This checks the original file digest and injects its recorded transitions as simulated GPIO changes with foreground pauses. All 3,581 changes arrived in order with matching levels, sequence and simulated capture times. The second check feeds the already filtered levels to the policy and compares a digest of the B-release times with a millisecond-by-millisecond run of the 2026.12.14.2 policy at each delay. It cannot establish that the 2026.12.12.2 device captured every electrical change.
