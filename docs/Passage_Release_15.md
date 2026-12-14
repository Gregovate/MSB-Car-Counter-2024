# Car .15 — passage qualification and optional HA diagnostics

Car [2026.12.14.2](incident-2026-12-13-rearm.md) supersedes the both-clear rearming rule below for qualified forward passages.

## Historical firmware 26.11.29.1

Normal forward traffic uses the original A trip as the timing reference.
An early B clear while A stays blocked preserves that timer. Qualification
turns the arch red. The next qualified B clear increments once and turns it
green. A B-first reverse crossing makes no change to the entry total.

For the #1140/#1141 pattern, a valid A-only event leaves a 100 ms window
after A clears. A B-only start within this window can recover the forward
crossing when A reappears with B. The configured delay runs from the original
A trip. A brief overlap suffices after that deadline. B clearing increments
once and refreshes the OLED at green. Both beams must clear before the next
car can count. Two isolated trips without overlap on the resumed fragment are
rejected. The original clear-gap length for #1140/#1141 was unavailable.
With Passage Debug enabled, completed records are appended to dated JSONL
files under the season folder and verified by readback. See the file manager
for download and the save-failure count since boot.

The sections below describe the historical .15 release.

## Observed failures and ownership

November 17, 2026: .14 counted pedestrians and at least one confirmed reverse
passage (26 -> 27). Consecutive reverse passages were inconsistently accepted.
Normal forward cars were also seen counting correctly. The idle pattern stopped
on rejected beam activity. Earlier source at 928d6c6 has the same counting defect:
both minimum-duration comparisons measure time since A tripped; B-first is not
locked out. There is no correct earlier timing implementation to restore.

Only Car is changed. Gate's firmware, thresholds, count windows and HA controls
remain unchanged. Existing GPIO assignments and all-day/official count storage
remain authoritative. No historical total is guessed or automatically corrected.

## Explicit qualification rules

A new passage starts only after both debounced beams have been observed clear.
A must activate while B is clear, then B must activate while A remains blocked.
B-first, simultaneous start, rebreak/ambiguous order and B clearing while A is
still blocked are rejected and locked until both beams clear.

At completion, each debounced beam must have been blocked at least
`minActivationDuration` (existing 100 ms). The longest continuous BOTH-blocked
interval must meet HA's `carDetectMs`/`waitDuration` (currently 500 ms). This
explicit overlap interpretation replaces the defective A-elapsed comparison.
Thresholds are frozen at passage start. The 50 ms debounce is preserved.
Fast legitimate vehicles with less than 500 ms overlap WILL be rejected; the
new diagnostic record supplies measured overlap for evaluating that setting.
Do not raise/lower it based on guesses.

Count once when both beams clear after a qualifying forward passage. Holding
both beams never repeats a count. The blocked alarm does not terminate the
transaction; a stopped car can finish later. There is no fixed cooldown after
a completed passage; six-second arrivals with a clear interval are supported.
Vehicles with no observable both-clear gap cannot be reliably separated by this
policy and must not be claimed individually validated. Booting mid-passage
requires a clear baseline before accepting any event.

Only an accepted passage resets the 30-second idle timer or writes normal arch
feedback. Unqualified/raw activity and rejected passages do not pause the idle
pattern. This means a pending stopped car does not change the arches until its
passage is accepted; alarms still report independently.

This is beam-pattern qualification, not semantic vehicle identification. A
person or group producing exactly the qualifying durations/order cannot be
separated from a vehicle with these two beams alone. Tests reject defined
walking-length/no-overlap patterns; live pedestrian exclusion still requires
field validation. Do not claim that all people have been proved excluded.

## Current recording behavior (26.11.28.1)

Turn Passage Debug ON once. Each completed ACCEPT or REJECT appends one JSON object to
`PassageDebug-YYYY-MM-DD.jsonl` in the active season directory, including during MQTT
outages. In Files, choose Current season, enter the filename and select Download.
Each record contains captured local start/end time, boot, event number, decision,
reason, timing and counts. Invalid RTC events go in PassageDebug-undated.jsonl.
The Files health panel and retained State/passageDebugSaveFailures topic report
failed writes or readback checks since boot. OFF stops new records. A reboot
starts a new diagnostic session with recording off and the failure counter zero.
Previously streamed events cannot be reconstructed by installing this version.

## Original .15 MQTT debug contract

- Command: `msb/traffic/CarCounter/Config/passageDebug`, exact ON/OFF, non-retained.
- Acknowledged mode: `msb/traffic/CarCounter/State/passageDebug`, retained ON/OFF.
- Events: `msb/traffic/CarCounter/Sensors/passageEvent`, non-retained JSON ONLY
  while enabled and connected. No diagnostic CSV, SD writes, offline queues or
  replay. Existing normal accepted-count records remain unchanged.
- OFF on boot AND each MQTT reconnect. Before subscribing, firmware clears the
  retained command and old event on the same ordered MQTT connection, then
  publishes OFF. PubSubClient does not expose retained flags in callbacks;
  the HA command must still use retain:false.
- ON emits a SESSION/WAITING marker so the dashboard does not display an old
  passage as a new-session result.
- Completion records include boot identity, boot-relative event number, RTC local
  start/end, order, acceptance/rejection reason, each blocked duration, total
  overlap and longest continuous overlap, frozen thresholds, count before/after.
  These times are RTC-local Central time, not UTC.
- One BLOCKED/PENDING record is emitted on timeout (if enabled), followed by the
  final COMPLETE decision for the same event when both beams clear. The timeout
  is an observation, not rejection. Events that occur while disconnected/off
  are not recoverable diagnostic history.
- ACCEPT describes physical qualification. If the clock/count system is not
  ready, existing undated-event persistence applies; before/after may remain
  equal. Check countPersistence/unassignedRecoveryCount in that circumstance.

## HA installation — additive, matching Greg's supplied split files

1. Append `home_assistant/car_passage_debug_switch.yaml` to
   `/config/mqtt_configs/switches/switches.yaml` (do not replace existing switches).
2. Append `home_assistant/car_passage_debug_sensor.yaml` to
   `/config/mqtt_configs/sensors/carcounter.yaml` (do not replace existing sensors).
   These are list entries without a new mqtt: wrapper.
3. Check HA configuration before reloading/restarting with the existing method.
   Both entities must appear: `switch.car_passage_debug`,
   `sensor.car_last_passage`. If HA adds a suffix due to a name collision, adjust
   the card to the actual IDs. No existing entity IDs or automations change.
4. Add `home_assistant/car_passage_debug_card.yaml` as one Manual card below
   Enter Timer Variables in the existing Admin dashboard. It shows OFF, waiting,
   or the latest decision, local times, before/after and timing table.
5. The switch waits for firmware acknowledgement; it does not assume success.
   After boot/reconnect it should show OFF. Turn ON only while testing, then OFF.
   Latest event is available to clients already listening, not replayed to a new
   MQTT Explorer session. HA may record diagnostic sensor history while ON under
   its normal recorder settings; no events are generated while OFF.

Official schema references checked November 17, 2026:
https://www.home-assistant.io/integrations/switch.mqtt/
https://www.home-assistant.io/integrations/sensor.mqtt/

## Validation and deployment handoff

25 host tests pass, covering the actual debounce/detector/debug/arch services
with a count callback and real counting/persistence separately in its existing
suite. Cases include consecutive reverse events, reverse->forward, walking-length
and no-overlap events, A-only, long A followed by short overlap, valid forward
pairs six seconds apart, holding beyond alarm timeout, single final count,
boot mid-passage, simultaneous start, wrap-safe millis and threshold boundary.
Debug OFF/ON/OFF/reconnect and non-retained event behavior are checked. HA YAML
parses and its OFF/waiting/decision card templates render. Preservation checks
pin explicit reviewed changes. No licensed ESP32 build was available here.

Firmware version/changelog at top of main.cpp is .15. Build locally using the
licensed ElegantOTAPro library before any device update. Read repository
Runbook_First_Production_Rule.md before production mutations; use the accepted
controlled OTA pattern, preserving existing counts and settings. No automatic
upload, HA installation, count correction or production setting change was
performed during this engineering work.

Field acceptance remains: .15 identity; healthy restored counts/settings; HA
OFF acknowledgement then ON; qualifying forward passage once; B-first reverse
rejected (unchanged count and idle effect); ordinary walkers rejected; slow/stopped
forward completion; OFF ceases passage messages. Review observed overlap before
changing Car Detect ms. Keep the prior .14 binary for rollback under the existing
procedure; rollback reintroduces its known false-count/arch defects.

## Car firmware 26.11.30.1

The November 30 field check on Car 26.11.29.2 showed late arch and OLED
feedback with Passage Debug off. The retained maximum beam service gap was
11,842 ms with zero dropped edges. That maximum includes startup and does
not identify which call blocked during the video.

The archived 2025 source in `src/CarCounterMain25.11.28.3-MQTTfix.zip`
sets pending flags for daily, show and hourly saves in `countTheCar()` and
appends the entrance log per vehicle. Car now uses that separation with
the current dated occupancy and count recovery mechanisms. A qualified
forward passage drives red. B clearing increments once, checkpoints to
flash and drives green with an immediate count display. Each eligible
entrance still gets its own log row. Daily and show text exports coalesce.
The hourly exporter builds and verifies its replacement over successive
loop calls, reading at most 256 source bytes per call. The previous complete
file is retained through replacement. The retained dated entrance totals
and the Gate-side balance calculation use the same contract as 26.11.29.2.

On the installed counter, check two successive A-first passes, releasing A
then B. Look for red during qualification and green with one OLED increment
on each B-clear. With Gate exits fixed, its live in-park balance should rise
by two. A B-first crossing should leave the entrance count unchanged.

## Car firmware 26.11.30.2

Eligible entrances mark the hourly buckets pending in RAM. The scheduled
30-second heartbeat authorizes one verified HourlyData.csv export when there
is pending work and SD is available. Idle loop calls advance that export in
blocks. Arrivals during a write remain pending for a later heartbeat.
A failed export retries on a later heartbeat. With no pending work, a
heartbeat leaves the file alone. The qualified red arch, B-clear green and
OLED update, per-entry log, and dated MQTT occupancy publications keep their
per-passage timing.

## Car firmware 26.11.30.3

An A-first approach takes the arches from the idle pattern and shows green.
A qualified forward passage shows red. Accepted B-clear increments the RAM
count and drives green with the OLED redraw before flash verification, serial
logging, MQTT, or the entrance-log append. If power fails between that redraw
and the checkpoint, the most recently displayed car can be lost on reboot.
Date, reset and recovery eligibility still apply. Dated occupancy publication
and the pending 30-second hourly export retain their .2 behavior.

If a stall delays a whole passage, replay now issues the qualified red transition
even when its first eligible sample is B-clear. It cannot reconstruct the visible
duration after the fact. Test two separate passes at the installed arches and
check the OLED on each B-clear.

## Car firmware 26.11.30.5

The December forward detector measures its qualification delay from A. A
qualified B can remain blocked indefinitely after A clears. Red stays on.
The configured stuck timeout (60 seconds at the park, measured from A)
raises the alarm once. B-clear completes one count and redraws the OLED
with green before publishing the alarm clear. The foreground drains beam
edges between heartbeat groups and between each of the 24 hourly topics.

## Car firmware 26.11.30.6

The seven December idle pin combinations each run for 500 ms after the
30-second inactivity interval. An ESP timer task clocks those phases during
foreground storage or MQTT work. The detector takes exclusive control of the
arch pins during a forward passage. Daytime warmup remains enabled.

December commit 1760015 used a 950 ms qualification timer starting at the
first stable A break, with the MQTT wait override disabled. A vehicle already
past that deadline qualified on the first stable B break. The current firmware
accepts the operator's configured wait. A clears independently, and a
qualified B-clear counts once, restores green and redraws the OLED.

## Car firmware 26.11.30.7

The second November 30 entrance recording (68.6 seconds, dashboard count
117 through 122) shows inconsistent red indications. One passage reports
229 ms A-to-B and 1626 ms total. The dashboard and camera use independent
delivery paths; their displayed transitions cannot measure GPIO latency.

A dedicated ESP32 task services the existing interrupt capture and debounce
every scheduler tick and advances the existing A-first passage policy. One
task makes the decision. Red follows live qualification and remains on after
A clears. A counted B-clear selects green and renders the incremented OLED
Cars line in the same update. Only the current lamp state is applied if
multiple historical edges were waiting. Idle steps yield the pins to a
forward passage. The configured A timer, debounce and alarm are unchanged.

A FIFO of 128 state notifications carries decided events to dated accounting,
the flash journal, occupancy publications and SD. The foreground cannot
replay the lamps. The displayed daily count includes accepted entrances
awaiting settlement. Settlement replaces each pending increment with the
dated total. During clock recovery or a reset boundary, display confirmation
waits for the dated count. A sudden reboot before journal commit can lose
pending RAM events. If the foreground stalls long enough to fill the FIFO,
the live task waits for space; the ISR continues capturing within its ring.
LIVE_TASK_START_FAILED indicates the task/queue could not be allocated.

The host test uses the 229/1626 ms passage and a second vehicle stopped on B.
With accounting paused it checks red through A-clear, then green and one OLED
increment at each B-clear. Draining both records produces no GPIO writes or
second display increment. Physical ESP32/OLED latency requires field verification.
