# December 2 Gate incident and Car candidate

Car last reported 26.12.01.3. Candidate 26.12.02.1 at e469379 moves routine maintenance to midnight through 05:59 local time. Part 2 recorded 50 Car host tests passing. ESP32 build and field verification remain pending.

Gate reported CORRUPT_PRESERVED. Its separate recovery procedure captures two matching USB reads and inspects a working copy before any device repair decision. The historical Car provisioning procedure is bound to one specific Car flash image. Its hash and authorization do not transfer to Gate. The Gate incident alone is not evidence of corruption on Car. Keep device images and counts separate.

[Gate acquisition and offline recovery record](https://github.com/Gregovate/MSB-Gate-Counter-2025/blob/review/overnight-journal-20261202/docs/GateJournalRecovery-20261202.md)

## December 3 SD collection at 09:29 local

Car EnterLog, nightly bucket and cumulative CSVs, and the dated closing snapshot agree on 382 official entries in buckets 108, 123, 100, 51, 0. Closing snapshot daily 385, season 3,960, official-complete true. The 382 passage rows had consecutive recorded ordinals. No reconstruction is needed for these recorded entrance buckets. Gate recorded 315 official exits; entrance timestamps alone cannot assign missing exit times. Operator evidence folder: `CounterRecovery-Dec2-20261203-092933`.
