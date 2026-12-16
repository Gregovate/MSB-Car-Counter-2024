# MSB Car / Gate Counter operating contract

## December 16, 2026 · Vehicle detection under review

The [detector comparison](Shared_Counter_Firmware.md#shared-vehicle-detector) supersedes the earlier shared qualification rule for the December 16 Car candidates. Each needs one uninterrupted debounced A interval at the applied Car delay, a later B activation and its release. The default Car delay is 950 ms. One A activation can earn at most one count. A separate A activation during the lead vehicle's B interval keeps its own start time. The candidate requires at least 100 ms clear on B before the next B cycle can count. The hardware test for this limit is pending.

Car 2026.12.16.2 matches the Gate input mode for a controlled comparison with 2026.12.16.1. Gate 2026.12.14.1 retains its separate qualification rules. Preserve the independent HA delays, raw beam reporting, immediate local feedback, official recording windows and reset schedules. Run both repositories' detector tests and peer checks for changes. A review branch does not establish the installed firmware.

**November 25 handoff for Firmware Refactoring Analysis Part 2.** Resume from `main` in all three repositories. Home Assistant owns the schedule, offsets and dated extension. Both counters consume those settings and return applied state, traffic observations and recording health. The paired source baseline is Car .31 / Gate .24. Production testing has been limited. Friday, November 27 is the first public-night field evaluation. November 24 telemetry confirmed both installed versions in TEST. Record Friday’s production observations in the linked system check.

[Show Controls integration and Friday checks](https://github.com/Gregovate/MSB-Show-Controls/blob/main/docs/friday-system-check.md) · [Car Counter main](https://github.com/Gregovate/MSB-Car-Counter-2024/tree/main) · [Gate Counter main](https://github.com/Gregovate/MSB-Gate-Counter-2025/tree/main)

**Part 2 source update, November 24.** Car .31 and Gate .24 implement the cutover and paired occupancy report. See [production build, cutover and acceptance instructions](Production_Cutover_20261124.md). The installed-version and unfinished-work descriptions below record the .30/.23 checkpoint. The November 24 telemetry below confirms installation.

**Owner decisions confirmed by Greg on November 24, 2026. This is the authoritative
operating requirement for BOTH repositories. Read this before modifying firmware,
Home Assistant settings, counts, resets, reports or analytics.** Historical notes
that describe 24/7 production vehicle logging are superseded by this contract.

## Season boundary: testing versus production

Everything being collected before the November 27 production cutover is TEST DATA.
The public show opens Friday, November 27, 2026 at **5:00 PM America/Chicago**.
HA currently uses **2026-11-22** for nightly testing. Greg may set the HA date to **2026-11-27** in advance or on Friday. Only equality of the accepted HA date and the valid local RTC date starts the one-time season transaction. That transition
must start a clean production dataset on both counters:

- Zero all active daily/hourly/show count baselines, including accumulated test
  show totals and test pending/recovery events in the NEW production dataset.
- Start fresh active entrance/exit traffic logs, event archives and show summaries.
- Preserve the test dataset separately as an identifiable archive. It must not be
  imported into production, restored into active counts, or included in capacity
  comparisons. Archived test records remain available for diagnostics.
- Coordinate RAM, NVS, SD checkpoints/exports, raw flash journal and recovery
  metadata as ONE restartable/idempotent transition. Deleting CSVs alone is wrong:
  persistent test snapshots could otherwise restore the old totals after reboot.
- Repeated HA date/settings publications and ordinary reboots must NEVER repeat
  the season reset or erase new production vehicles. Repeating an already applied
  date command is a no-op. Do not format OTA slots or erase partitions to reset.
- Transition status and any failure must be explicit. Never advertise a completed
  production reset while only part of the durable dataset has been reset/archived.

This is a production-start action, not a reset on every HA reconnect or daily
settings transaction. The normal nightly daily resets remain separate.

## Official show traffic only

Qualified passages increment the live daily entrance/exit counter throughout the day.
Each passage increments its local-hour MQTT bucket (Cars/hour/00 through 23).
Cars/hour/json carries the same live buckets on the next snapshot. Hourly MQTT
buckets span the calendar day and roll over at midnight. Production hourly CSVs
and nightly reports use the separate official series. Car arch feedback remains enabled. The configured daily reset clears the live count
before show counting (at the delayed opening for Gate). Outside the recording
window, persist the live count as a recovery checkpoint. Only eligible passages
enter the official event logs, hourly buckets, season totals and nightly reports.
Gate uses the retained live entrance total minus its daily exits throughout the day.

Physical beam sensing, occupancy/stuck-beam protection and alarms must continue
working outside the logging window. Disabling logging must not disable sensing
or declare an occupied beam idle. Weather/status diagnostics are distinct from
vehicle traffic records and are not guest counts.

## HA owns the schedule and offsets

**The show start time is always 5:00 PM. HA supplies it.** HA also supplies closing
time, the approved device offsets/grace periods, season dates and extension.
Firmware validates and persists the complete operating-settings transaction for
reboot/MQTT-offline use. Do not duplicate schedule ownership in a separate timer,
a hard-coded firmware clock rule or a new manual occupancy-baseline workflow.

| Item | Required behavior |
| --- | --- |
| Car nightly baseline | HA resets daily entries at 4:59 PM (opening minus one minute). Official entrance recording begins at 5:00 PM |
| Gate nightly baseline | Zero later, at its HA-controlled opening delay |
| Gate opening delay | Keep HA's existing delay; most recently observed +10 minutes |
| Gate closing grace | Keep HA's existing closing delay; most recently observed +25 minutes |
| Extension | Apply the HA-authorized extension to the windows; normally **0 minutes** |
| Gate drain | Continue official exit counting through its delayed closing window plus approved extension |
| Reboot during a show | Restore accepted counts; never reset them merely because the device rebooted |
| HA/MQTT outage | Continue from saved accepted settings and local durable recording; reconnect must not reset/recount |

### Why Gate's timing differs

**It takes a MINIMUM of 13 minutes to traverse the park at 5 mph.** This is Greg's
operating fact and the reason Gate cannot use the same start/stop window as the
entrance. A +10-minute Gate reset opens its count window before the earliest
expected new guest exit, around 5:13 PM. It is not an instruction to replace the
chosen HA offset with a hard-coded 13-minute offset.

Congestion can make traversal longer than 13 minutes. Gate's closing grace and
approved extended minutes allow the last cars to drain. Do not force occupancy
to zero to conceal remaining cars. A nonzero balance at cutoff needs review;
software must not invent exits or silently grant an unapproved extension.

### Applied-setting discrepancy to reconcile before production

The last supplied Car .29 telemetry (November 24, 09:54 local) reported:

    showStartMin = 1020       # 5:00 PM
    resetMinute = 1019        # 4:59 PM
    resetOffset = -1
    countStartMinute = 1020
    countEndMinute = 1090     # 6:10 PM for the temporary 6:00 PM test close

Greg confirmed the 4:59 PM daily reset is intentional. Keep
`input_number.carcounter_start_offset_min` at **-1**. It prepares the zero
baseline one minute before HA opens official entrance recording at 5:00 PM.

The last observed Car end/grace helper was +10 minutes. If the requirement is to
stop entrance logging exactly when HA closes the show plus approved extension,
`input_number.carcounter_end_offset_min` must be **0**. Gate's delayed end remains
separate and must be preserved. Do not silently change a helper or claim the
applied timing matches the requirement without verifying State/resetMinute and
State/countStartMinute/countEndMinute on the device. This documentation does not
apply a live HA setting or reset any counts.

## Days actually open

HA's manual Reset Days Running action sets the actual count on the local date.
The stored adjustment carries forward over subsequent scheduled open days and
survives reboot. November 27 is day 1. If November 28 closes for weather,
set November 29 to day 2 and November 30 becomes day 3. Car also sends the
season-qualified adjustment to Gate. This operation leaves vehicle totals alone.

## Occupancy and capacity analysis

The nightly tracked-guest baseline is **0 at show opening**, supplied by the
existing operating/reset policy. Do not ask Greg to recount an opening baseline
for every night. Entries build it; eligible exits reduce it. Gate's later daily
counter reset must not erase entrance vehicles already admitted since 5:00.

Record/report hourly official entries, official exits, hour-end occupancy and
observed peak occupancy. Administrative resets/snapshots are NOT passages.
Use the firmware's accepted show qualification and actual HA windows; do not
subtract unrelated 24/7 totals or label hourly exits as cars-in-park.
Preserve uncertainty for missing/undated/capture-loss events; never clamp a
negative discrepancy to zero or manufacture missing passages.

Fridays, Saturdays (especially Saturdays), and **December 23** are the important
high-volume comparison nights. Light current tests validate operation only; they
are not evidence of park capacity. Observed peak occupancy is not automatically
a rated/safe capacity limit or a waiting-time model.

### Original show-night MQTT count flow

In the 2025 show, every accepted entrance caused Car Counter to publish that night's running entrance total to Gate Counter over MQTT. Gate used the received value directly: **cars in park = latest nightly entrance total − Gate's nightly exit total**. Receiving the same entrance total twice therefore did not add a car. A Gate exit reduced the balance even during a lull at the entrance. Gate reported the resulting balance back to the system.

The provisional occupancy buckets are **0–100 LIGHT, 101–145 MODERATE, and 146 or more BUSY**. The [park captain runbook](https://github.com/Gregovate/MSB-Show-Controls/blob/main/docs/operator_runbook.md#provisional-park-traffic-ratings) holds the operator guidance and the open question of how fill and drain rates should affect the rating.

### Occupancy availability across traffic levels

Car publishes its absolute running total on `Cars/EnterTotal`. Gate replaces its entrance reading on receipt and subtracts its own running exit total. Every accepted exit updates the signed balance, including after closing. Repeated entrance readings leave it unchanged.

At local day change both devices close the prior day and clear daily counts. Their scheduled resets still run at independently configured offsets. Gate's reset clears its exits and preserves Car's accepted entrances. Season counts survive both daily resets. The firmware schedule validator requires the effective counting window to finish by midnight.

On reboot each counter restores its own verified checkpoint and reset date before publishing counts. Gate keeps its last same-day entrance balance across reconnect and accepts the first valid retained EnterTotal immediately. If Car was offline across a scheduled reset, the broker may still hold its previous total until Car republishes. Car republishes on a passage or its regular heartbeat. During a network outage its local exit log can still use the accepted baseline. Additional entrances during disconnection reach Gate with the next absolute snapshot. A physical passage during loss of device power cannot be reconstructed from these totals.

The Show Controls sign traffic patch (commit 682d9abb5) checks MQTT availability separately and reads the existing count and traffic entities. A Gate balance can outlast its last entrance message; public guidance still needs online counters and current reports. The bridge's automatic closing sequence (461ce7176) is a separate schedule change. Neither sign patch changes the counter MQTT topics.

HA displays Gate's fresh production balance. Closing changes admissions and reporting independently of occupancy.

### Sunday, November 29, 2026 field result

Preserve the exported totals of **722 entries and 724 exits**. The last entrance (#722) was recorded at 8:53:02 PM Central. Gate exit #724 at 9:00:13 PM closed the supplied log at **−2**. Greg's vehicle was already inside before show counting began and exited between 5:25 and 5:38 PM. A volunteer also pushed a sign backward through the Gate beams, producing one exit count. These two witnessed circumstances explain the closing difference exactly: 724 logged exits less one sign and one pre-show vehicle leaves 722 exits attributable by balance to the night's 722 admissions. The witnesses establish the explanation; the exact exit row for each remains unverified. This is a reconciliation of totals, not a passage-by-passage visual audit.

**Live occupancy and trip history remained unreliable.** Gate recorded `unknown` for in-park cars on 499 of 724 exit rows. In the same 5:00–9:10 PM history window used for Friday and Saturday, Sunday's occupancy graph showed long flat stretches while traffic continued. At 7:00 PM the CSVs gave 506 entries minus 440 exits (66); at 7:46 PM they gave 617 minus 588 (29). The travel-time history showed sparse five-minute aggregates near 15 minutes; the live model used a 15-minute assumption below 80 cars. These readings cannot validate actual trip duration. HA raw Gate history showed −2 at 9:00:14 PM, then −3 at 9:04:27 and −4 at 9:11:03. Both later updates fall after the last supplied CSV row. Their causes are unverified and they do not revise the exported totals.

## Reports, weather and shared-code rules

- Keep daily show summaries, hourly show buckets, CSV downloads, date selection,
  copy-for-email and print/PDF available. Greg emails reports after each show.
- Car's EXTERIOR DHT22 is the official outdoor temperature source. Gate's sensor
  is inside the metal/battery enclosure and is an unofficial backup, not a
  replacement for official outdoor report temperature.
- Preserve valid show-temperature averages across reboot and report rewrites;
  never fill missing historical samples with today's reading or a guessed zero.
- Common modules, data types, payload schemas and topic suffixes must be identical
  and enforced by peer verification. Device roots, pins, hardware/display roles
  and HA-configured Gate offsets are legitimate device configuration differences.
- Keep the existing OTA update capability. Greg builds locally with licensed
  ElegantOTAPro and flashes each ESP32 himself.

## Implementation and installation status

Car .31 and Gate .24 implement the date-matched cutover, show-only production recording, dated occupancy and weather-closure day adjustment. The release notes describe storage recovery, report evidence and field acceptance.

At 11:26 AM Central on November 24, the devices reported Car `25.12.03.2-modular-test.31` and Gate `25.12.28.0-modular-test.24`. Both reported `productionSession=TEST`, the November 22 test calendar, journal and archive health OK, and zero dropped beam edges. Car reported one unassigned recovery event, Gate zero. This establishes the installed test baseline. Friday production acceptance is pending.

## Passage logging and storage workload (December 3 operator clarification)

The primary job is to count vehicles. Preserve December 2025 beam and arch timing, prompt OLED and MQTT count updates, counting through network outages, the existing recording windows and reset schedules, and accurate hourly, daily and season totals.

EnterLog.csv on Car and ExitLog.csv on Gate are seasonal traffic-analysis logs with one row per recorded passage. Each can grow well beyond 20,000 rows. Append the passage once. Counting the next vehicle must never require reading, sorting, verifying or rewriting the accumulated log. ShowSummary.csv and ShowSummaryBuckets.csv accumulate roughly forty nightly rows. Preserve the official buckets independently from live daily totals.

Keep season-wide analysis on the laptop or reporting system. Existing downloads, diagnostics, SD retries and journal maintenance must yield to counting. A scheduled maintenance window alone does not guarantee a bounded delay. A refactor preserves these priorities and does not introduce new storage workflows without operator agreement.

Candidate source review: both passage handlers open the seasonal log for append and close it synchronously. Gate also calls count-state persistence and daily/show exports in its counting path. Car queues summary exports and performs immediate count-state persistence if flash commit fails. The candidate defers routine journal archive and bank reclamation to 00:00–05:59 local. Installed timing with large files remains unverified. Exercise back-to-back vehicles with logs well above 20,000 rows, slow or unavailable SD, and a concurrent existing download. Compare recorded passages, buckets, beam service intervals and live feedback against the baseline.

## Passage capture and live MQTT acceptance, December 3

Every qualified physical passage must advance its live counter once. Apply the existing production window to the captured passage time when assigning the official hourly, daily and season counts. A test or volunteer outside that window must still be observable. Preserve the December 2025 beam qualification, rearming and lamp timing, the immediate local count display, the existing MQTT topics and the scheduled resets.

Slow SD writes, a season log of more than 20,000 rows, archive verification, a web download, sensor reads and a slow MQTT socket must not hold the passage detector or the next local count. With the broker reachable, independently observe each expected running total at the subscriber as cars pass. During a network outage keep capturing locally and publish the current absolute totals on reconnect. Repeated retained values must be safe for Gate occupancy. A final total alone cannot establish delivery timing. A zero ISR overflow count alone cannot establish that every qualified passage reached the counter.

The installed 26.12.03.2 firmware and the 26.12.03.3 journal capacity candidate have not passed this acceptance. The bank rollover and full-journal regressions have separate tests. With the Car foreground deliberately stopped, the host exercised the actual live task's sample handler at one qualified forward passage every 1.8 seconds. On the 26th passage the 128-notice accounting queue would block a producer send at trace time 46,951 ms. The OLED had advanced 25 counts. This demonstrates a software limit under an injected stall. The number of real vehicles during the December 2 Gate gap remains unknown.

The 26.12.03.4-review source records individual qualified passages with an invalid production clock in the existing undated recovery path. A healthy journal can retain the passage timing, and NVS independently retains the unassigned count. Missing count baselines also preserve off-hours crossings for review. Undated events do not enter official buckets automatically. Failed retained count writes are retried from current state after recovery, including a newer total or a scheduled reset. The retry represents the current total. It cannot provide a historical stream of broker receipts for an offline period.

Gate's journal commit still precedes the live exit publication. The routine daily and season text exports now run after the handler and coalesce to the latest totals. If the flash write fails, the handler immediately attempts an independent SD checkpoint. The per-vehicle exit CSV append, the fallback checkpoint, and broker writes still run synchronously. Qualifying the next exit and delivering MQTT still depend on foreground progress. This source is for review and does not meet the real-time release requirement.

Car's live task handles the arch and OLED. It can wait indefinitely on a full queue handed to the foreground. Dated accounting, its live MQTT publication, and the entrance CSV append also depend on foreground progress. The MQTT retry addresses a failed publish after foreground service resumes. This source is for review and does not meet the real-time release requirement.

From the Car repository, run the independent host acceptance probe with `python tests/test_live_passage.py --stall-probe` in a host test environment with g++ available. It exits with an error if the producer would wait for the foreground during the 100-passage trace. The ordinary host suite tests the two-passage trace with the actual queue capacity. Both use the production sample handler and a simulated display and network.

The spare Car Counter is the operational hot swap. It has the installed unit's IP and MQTT identity. Keep it available in its existing configuration. Host tests require neither counter, the live beam wiring nor the arch.

For release, drive a known trace through the full path while storage is delayed and while the broker stalls and reconnects. Compare input passages, local acceptance, subscriber-receipt order and latency, individual passage evidence, and the recovered official buckets after a restart. Include two closely spaced vehicles, a held vehicle, reverse traffic, a show boundary and the scheduled reset. Record the worst observed delays under the tested traffic rate and storage load. An ESP32 timing run and physical arch observation remain outstanding.

## December 3 passage priority candidate 26.12.03.5-review

Both counters last reported 26.12.03.2 in the park. The following results are from host tests of the review branch.

- Car's arch/OLED task and its dated accounting code consume independent cursors into the same 2,048-edge interrupt buffer. Each uses the existing passage policy. A change to the beam delay is recorded in the input stream so a delayed reader applies it to the correct vehicle. The arch task no longer sends an event to a full foreground queue. For 100 forward vehicles spaced 10 seconds apart, and again at 1.8 seconds apart, the host held accounting for the entire trace. The simulated OLED advanced once at each B-clear. Both accounting and the OLED ended at the same expected total, with zero raw-buffer drops.
- Gate replays the original A-activation deadline when B was already blocked and foreground service missed that instant. In the 100-vehicle test at six cars per minute, B rose 60 ms after A, inside the 100 ms minimum. Counting resumed with the original timestamps and counted all 100. Gate sends the live exit and occupancy before its flash commit, refreshes the two OLED count rows, and then appends the CSV. Timing diagnostics follow the count.
- Both seasonal passage files receive their existing CSV fields and CRLF in one append write per eligible crossing. The host verified the complete new row and the untouched 25,000-row prefix. The flash count checkpoint and fallback SD recovery path remain in use.
- The archive worker copies or verifies one immutable record. The counting loop polls its result. An incomplete, failed, invalidated or mismatched work item cannot authorize reclamation. Once all victim records verify, the retained bank gets its recovery receipt. A service pass erases and verifies at most one 4 KiB sector. A restart can finish an interrupted authorized retirement from the existing receipt. The host injected passages while sectors were being retired and reopened copies of the flash at intermediate sector boundaries.
- The existing MQTT connection attempts each socket write without a timed retry. A short or refused write closes that stream, allowing the existing reconnect and absolute-count republish paths to recover. The tradeoff under sustained backpressure is reconnecting instead of waiting in the count handler. Incoming fragmented packets are held until complete. Oversized incoming packets are skipped in bounded chunks under the current PubSubClient buffer limit. No second network identity is used. The socket test uses a real host socket pair, short incoming fragments and a deliberately full send buffer.
- The interrupt buffer is finite. A blocked foreground can still delay the subscriber's observation of a later passage while the previous CSV append, an SD fallback checkpoint, first-use verification of a blank flash bank or another synchronous device operation is in progress. The fast Car display remains subject to a valid counting baseline and the dated reset boundary. The bench results establish the behavior under the tested inputs and do not establish installed display or subscriber latency. ESP32 build, real storage and subscriber timing remain open. The review candidate does not carry production timing sign-off.

Each repository passed 54 host tests for this candidate, including power-cut recovery and the existing recording-window and reset cases. Both peer source checks passed.

Run the host suites with `python -m unittest discover -s tests` from each checkout. Run `python tools/verify_modular.py --peer <other-checkout>` to verify shared source and the pinned device contracts.

## Operating settings at midnight (26.12.07.1-review)

Home Assistant publishes dated operating settings every five minutes, including midnight park time. On December 7 the Car Counter recorded the December 7 packet at 23:59:59 on December 6. Both devices allow an otherwise valid transaction for the next calendar day to wait in RAM during the last five seconds of their RTC day. They keep the current settings active and recheck the date one second after the expected rollover through the normal scheduler. Duplicate deliveries do not extend the wait. The usual validation, persistence and recording-year rules still apply. If the RTC fails to advance, the counter publishes a rejection.

Use `System/settingsHealth` for current status, `System/settingsLastRejection` for the last rejected packet and its RTC timestamp, and `State/operatingSettings` for the accepted settings. A historical notification can remain visible after health returns to OK. Both counters publish rejection details when a rejection occurs.

## Verify the day that closed (2026.12.12.1)

Both counters track the recording date for which they verified both show CSVs and committed the closing checkpoint. The date starts at zero on boot. Same-day setting or calendar changes still require a new export. A message for the next day can arrive before the count service advances the date, including a retained message or one queued at 23:59:59. It leaves the completed day intact.

At rollover, the count service checks the completed date against the day being closed. The hourly export must still be healthy and idle on a day with official traffic. Existing count, pending passage, SD checkpoint, passage log and journal checks remain in effect. Daily resets, show windows, extensions, season totals and the midnight to 6 a.m. maintenance window are unchanged. No delay in Home Assistant is required.

A restart restores counts from durable records. It cannot create a clean receipt for an unverified interval. Version 2026.12.12.1 left existing holds in force. See the [automatic verification and recovery procedure](NightlyJournal.md) for later builds. A matching season total alone cannot confirm an SD write.

Run `python tests/test_summary_rollover.py` in each checkout. The host test connects the device MQTT callback, scheduler, count service and journal verification using simulated storage. It covers both arrival orders, calendar updates, retries, replay, restarts and failed writes. The December 11 Gate example uses 896 official exits in five buckets (197, 260, 277, 156 and 6) and 9,384 season exits. The ordering defect reproduced on the previous source. The actual order at Gate on December 12 is unknown.

## Automatic cleanup after verification (2026.12.12.2)

Both counters release a clean night's journal automatically during overnight maintenance. Keep one current restart checkpoint, all season files and the daily backups. The operator has nothing to acknowledge after a verified clean night.

If the counter missed the original close confirmation, it may reconstruct that confirmation from complete matching evidence for one closed show. Verify the entire retained interval, production card, passage rows, all official hourly CSV values, both reports, reset, closing snapshot, rollover and current count checkpoint. A known write failure or conflicting evidence still requires recovery. A pre-opening check may resolve the warning. The existing midnight to 6 a.m. window still controls bank release.

Home Assistant independently backs up both counters when the [nightly backup package](https://github.com/Gregovate/MSB-Show-Controls/blob/main/docs/counter-sd-backup.md) is installed. It verifies the dated ZIPs on the HA host. The counters use their local production records to verify a close even during a network outage.
