# Firmware Refactoring Part 4 — park time

## Recording clock discipline in 2026.12.18.6

Both targets build from the shared .4 line. Car's .5 single-incident image exception is intentionally absent. Do not reinstall .5 for this change. Normal OTA updates preserve the journal and settings. Do not flash during live counting. Greg builds and flashes each counter locally.

The DS3231 supplies local passage timestamps and schedule dates. The foreground loop observes the second tick between consecutive reads within 160 ms. It compares that tick with the most recent NTP reply advanced by elapsed monotonic time, never the age of a cached RTC string. DNS and UDP stay on the background task.

On both HTTP and retained MQTT, check these additional timeStatus fields.

- rtcHealth describes the recording clock. Aligned requires absolute offset plus estimated uncertainty at most 400 ms. Deferred means outside tolerance and waiting for a safe write. Measuring means no current tick measurement. Check RTC date/time requires investigation. The existing health and correctionMs refer to ESP32 system synchronization only.
- rtcOffsetMs is estimated RTC minus NTP in milliseconds. Positive means fast. rtcUncertaintyMs includes half the tick interval, half network round trip, 5 ms handling and 100 ppm estimated reference drift. Both are null without fresh evidence. These are estimates relative to the selected server. A wrong server or a stalled clock invalidates conclusions about actual time.
- rtcLastSync and rtcCorrectionMs report the last successful RTC adjustment and estimated signed correction since boot. An already aligned clock needs no write. A write is read back and alignment requires a subsequent measured tick.

Compare fresh reports using the same reference. For a one-second check require both Aligned and absolute difference of offsets plus both uncertainties under 1000 ms. A retained message alone cannot prove freshness. Individual logged passage timestamps still have whole-second resolution. Prior logs remain unchanged.

Corrections require a valid RTC, at most 10 seconds estimated error, a network round trip at most 200 ms, matching local minute and date, and a target strictly later than the latest committed journal timestamp. Writes are confined to seconds 12 through 47, near the start of a second, from 06:00 until before 16:30 and more than 30 minutes before both HA opening and reset. Active show, unsettled storage, pending beam edges or lack of ten quiet seconds prevent adjustment. No automatic date, DST-hour or battery-loss repair. The clock continues offline. Wrong dates or large discrepancies require inspection. No polling delay or wait for a second boundary is introduced.

## MQTT dashboard contract since 2026.12.18.3

Both counters publish a retained JSON snapshot on broker connection and during each 30-second telemetry cycle. Subscribe to the exact case-sensitive topics below.

- Car uses `msb/traffic/CarCounter/System/timeStatus`
- Gate uses `msb/traffic/GateCounter/System/timeStatus`

The shared formatter also serves GET /timeStatus. Each transport samples at request or publication time. The original JSON keys are primary, backup, active, lastServer, lastSync, correctionMs, rtc, rtcAgeSec, system, source, health, pending and saved. Treat null correctionMs as unknown. System and RTC timestamps use Wisconsin local time. Use heartbeat freshness to flag stale retained data. Verify system advances on the next publication. A new snapshot does not force another NTP request. The settings form remains on each device. No MQTT write command was added.

December 17 2026. Car 2026.12.17.3 starts from deployed de4d5e4 (Gate detector and Car arches). Gate 2026.12.17.1 starts from 43fb072. Both use the same ParkTime source, time controls and tests. Branch `review/park-time-20261217`. Greg builds and flashes each matching target locally. The new firmware requires one normal OTA installation per device. Subsequent settings changes run live.

## Operation

Open the device file manager at 192.168.3.31 (Car) or 192.168.3.30 (Gate). Time and synchronization refreshes every five seconds independently of SD. Expand Time servers, edit one or both, and apply. Configure each device separately. Wait for Saved and check the active server and last successful synchronization. Volatile means the setting may be lost on reboot. The HTTP acknowledgement only means queued. Settings use one NVS blob independent of the journal and OTA partitions. No HA changes.

Both counters try 192.168.3.1 first, then time.cloudflare.com via DNS on UDP 123. Normal polling every 15 minutes. While using backup, retry the primary every five minutes. If neither succeeds, use the DS3231 and retry every minute or on Wi-Fi reconnect. Off-season backup requires a configured Wi-Fi network with internet access. Verify the router actually answers NTP on the park LAN. If not, Backup active is expected. The two endpoints are unauthenticated standard NTP. Use a trusted LAN. Live changes use a background task for DNS, requests, storage and retries. No restart, Wi-Fi disconnect, count change or beam reinitialization.

## Clock contract

GET /timeStatus reports Wisconsin local time, configured pair, active host, last successful host and time since boot, signed system correction in ms (positive advances), RTC sample and age, system time, source, health and settings persistence. No prior valid clock means no correction value. The correction estimates network time at receipt using half the round trip. It is not measured RTC drift. A larger first correction is possible because the DS3231 reports whole seconds. The embedded page sends POST /timeSettings with form fields primary and backup and X-Park-Time header.

System time is seeded from a valid local RTC, then set from successful network replies. Only the guarded foreground procedure above may correct the DS3231. Network time cannot assign a recording date or season. ESP32 system time in this build is limited to the signed 32-bit epoch range.

## Validation

Host regression suites include the real time worker with fake network and clock hardware, switching hosts and moving the system clock forward across midnight and backward with an active passage, total network loss, reconnect and rejection of malformed, stale-token and slow replies. Existing count, calendar, journal and beam tests cover their own boundaries. Run python -m unittest discover -s tests and python tools/verify_modular.py in each checkout. Full peer verification has pre-existing manifest differences outside this change.

Before field acceptance check the installed versions, restored totals, actual server, RTC versus system and storage warnings. Outside public traffic, observe a controlled passage while applying settings, verify one count and unchanged boot time. Confirm backup with the primary unavailable, then offline RTC and return to primary. Do not change the RTC date to force rollover. Check the next natural midnight for one close per date and correct season paths. The previous Car archive verification warning remains a separate issue.
