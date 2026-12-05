# December 2 Gate incident and Car candidate

Car last reported 26.12.01.3. Candidate 26.12.02.1 at e469379 moves routine maintenance to midnight through 05:59 local time. Part 2 recorded 50 Car host tests passing. ESP32 build and field verification remain pending.

Gate reported CORRUPT_PRESERVED. Its separate recovery procedure captures two matching USB reads and inspects a working copy before any device repair decision. The historical Car provisioning procedure is bound to one specific Car flash image. Its hash and authorization do not transfer to Gate. The Gate incident alone is not evidence of corruption on Car. Keep device images and counts separate.

[Gate acquisition and offline recovery record](https://github.com/Gregovate/MSB-Gate-Counter-2025/blob/review/overnight-journal-20261202/docs/GateJournalRecovery-20261202.md)

## December 3 SD collection at 09:29 local

Car EnterLog, nightly bucket and cumulative CSVs, and the dated closing snapshot agree on 382 official entries in buckets 108, 123, 100, 51, 0. Closing snapshot daily 385, season 3,960, official-complete true. The 382 passage rows had consecutive recorded ordinals. No reconstruction is needed for these recorded entrance buckets. Gate recorded 315 official exits; entrance timestamps alone cannot assign missing exit times. Operator evidence folder: `CounterRecovery-Dec2-20261203-092933`.

## Production candidate 26.12.03.1

Car supplies the historical entry counts compared from year to year. Keep its entrance records, five official buckets and season total independent from Gate's traffic estimates. The ordinary production environment includes the overnight maintenance changes, fixes the production pending-count NVS namespace and retains flash-fault status after a successful SD restore. Host tests exercise pending-count persistence across boot, the real count callback with 25,000 existing passage rows, and the normal beam and arch behavior. Hardware timing on a slow SD card and field installation remain outstanding. The Gate journal repair image is specific to Gate and must never be used on Car.

## December 3 Car status before the application update

Greg read `/storageStatus` on espCarCounter at 192.168.3.31. Installed firmware 26.12.01.3 reported /CC/2026, SD available, counts ready, journal OK, archive OK and 1,536 free journal records. Beam capture was OK with zero drops. Passage-debug save failures were zero. The live daily total was 5 and the official season total was 3,960, matching the December 2 closing snapshot.

The Car application candidate is 26.12.03.2 at `5684803`. It uses routine midnight–05:59 local journal maintenance. Car does not request the December 3 daytime catch-up authorized for Gate. Check the installed version, journal state, available capacity and totals again after the application update. A quiet, fully reclaimed journal has 3,249 free slots and one recovery checkpoint. The 1,536 figure above is the pre-update observation.

## Installed Car 26.12.03.2 on December 3

Greg confirmed espCarCounter reported 26.12.03.2 after its 12:09:23 PM local boot. The 12:09:52 PM heartbeat reported 5 live entries and 3,960 season entries, matching the pre-update reading. MQTT reported SD, count persistence, pending counts, flash journal and beam capture OK; production session READY; zero unrestored daily counts, zero unassigned recovery counts and zero beam capture drops. Free journal capacity was 1,536, with routine archive work deferred until midnight. These readings verify restoration through the OTA reboot. A physical passage and the first overnight archive on the updated Car still need field confirmation.

The retained settings rejection was stamped 2026-12-02 23:59:59 local. At that moment the device rejected a December 3 issued date. The new boot reports settings health OK_RESTORED. The Config transaction displayed for December 3 requests a 4:59 PM reset, 5:00 PM official opening and 9:10 PM cutoff (9:00 PM plus 10 minutes grace, zero extension). State/operatingSettings, State/countStartMinute and State/countEndMinute are the device's applied values; those topics were collapsed in this capture. The DHT reported WARMING_UP, no sample yet and zero failures at the first heartbeat.

## December 2 rollover replay and full-capacity qualification

The recovered Gate flash contained valid records with overlapping sequence ranges across its two banks. To test the exact ordering, the host fixture appends through 2,439, archives the records, retires bank 0, then continues through 4,066 with maintenance paused. It reopens copies at 4,064, 4,065 and 4,066. With the 26.12.01.3 journal sources (Gate d231a0d and Car ccca59e) the copy at 4,065 reports Corrupt. Both 26.12.03.2 journal sources (Gate 5d8d49f and Car 5684803) reopen all three copies and reconstruct every synthetic snapshot from flash and the archive, including hourly and official buckets, daily counts and a distinct season total. The append path writes to the newest bank and switches only to an unused bank. This verifies the specific rollover fix. The cause and exact number of the unobserved December 2 passages remain undetermined.

A separate host scenario found a full-capacity fault in 26.12.03.2 on both counters. After 3,250 durable records and one refused append, the overnight worker copied and verified the 3,250 records on mock SD. It then reported FLASH_NOT_READY with zero free slots because its health check also blocked retirement of a full, readable journal. Neither field status cited above showed a full journal.

The 26.12.03.3 candidate lets a full journal use the normal verified retirement path during the existing authorized window. A mismatched SD record still blocks erasure, and a flash read failure still stops the worker. The regression requires reclamation without reboot, 3,249 slots free with one recovery checkpoint, the correct dated counters after reopening and a subsequent successful append. A separate 20-cycle test checks repeated bank reuse with 25,000 simulated passages, one checkpoint per cycle, and a reopen between bursts. These are host tests. Operation on the park SD cards, the duration of the maintenance window under field load, and 26.12.03.3 installation require separate confirmation.

A flash record per passage cannot be guaranteed when the journal has no space. Count checkpoints, resets and corrections also consume records. The pre-show checks are journal health, free records and the last completed archive. A report of DEFERRED_UNTIL_MIDNIGHT says when the worker can run again. A quiet fully reclaimed journal holds one checkpoint and reports 3,249 free records.

## December 3 installed Car boot at 2:19:40 p.m. Central

Greg reported the hardware ID and MQTT for the installed `espCarCounter` on `26.12.03.5-review` (source `33a86d5`). The 2:20:09 p.m. heartbeat was 29 seconds after boot and reported 8 live entries and a season total of 3,960. The earlier 12:09:52 p.m. heartbeat on `26.12.03.2` reported 5 and 3,960. There was no immediately pre-flash count observation or observed post-boot passage in this snapshot.

The counter reported count persistence, pending counts, SD, RTC, journal and beam capture OK, production session READY, zero unrestored or unassigned counts, zero reported capture drops and 1,533 free journal records. Daytime archiving was deferred until midnight. The restored operating settings report a 4:59 p.m. live reset and an official entry window of 5:00 p.m. to the 9:10 p.m. cutoff with zero extension. Applied State topics report 500 ms for beam wait and car detection. The separate Config beam-wait topic displayed 950 ms. The last rejected command was dated December 3 and arrived when the device RTC still read December 2 at 11:59:59 p.m.

The beam-service maximum was 3,645 ms. The timer starts during setup before the first reader drain and retains its largest interval. The snapshot does not timestamp that interval or measure the delay from B-clear to an MQTT subscriber. The DHT had not attempted its first read and reported zero failures. The separate System/time value was 1:15:34 p.m.; the passage handler publishes that topic on an entry. The heartbeat supplies the current observation time.

This confirms installed startup and MQTT connectivity. Physical arch/OLED response, delivery of an individual count to the subscriber and timing under slow SD remain open field observations.
