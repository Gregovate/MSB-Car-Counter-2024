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
