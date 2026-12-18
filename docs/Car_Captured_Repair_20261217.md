# Car 2026.12.17.2 — captured input repair candidate

## Deployment baseline and scope

Greg's December 17 screenshot confirms installed Car 2026.12.16.2 at 192.168.3.31, daily 555, season 13195, journal OK, 1579 free records, capture drops 0, and journal maintenance WRITE_VERIFY_FAIL. Those are historical observations, not values to write back. Preserve the archive warning and all counts.

Build branch: review/car-captured-repair-20261217. Greg compiles and flashes locally. Gate firmware is unchanged. This candidate includes the .16.3 RAM decision history, plus the captured-input repair below. It is not a claim of 100% field accuracy or a reconstruction of missing guests.

## Repair

Car .16.2 polled GPIO for decisions while separately retaining raw interrupt history. A full transition between polls could therefore be present in raw capture but absent from counting. Car now consumes the same BeamCapture.cpp and BeamTimeline.h input implementation as Gate. Both files compare byte-for-byte with the reviewed Gate checkout. Input mode INPUT, pin order A=33/B=32 and all HA settings remain intact.

The live worker calls Gate's unmodified PassagePolicy::update with the HA setting at capture time. The count belongs to the debounced B release. Only worker decisions reach accounting. The arch presents the final live state after a delayed drain without replaying old flashes.

The shared Gate debounce requires a change to persist more than 50 ms. This is one millisecond later than Car's .16.2 first-observation filter at its boundary; a pulse ending exactly at 50 ms remains rejected. Timestamp expectations in the native tests explicitly reflect this boundary.

A capture overrun now invalidates the partial crossing and requires a known clear lane. A marker resets the accounting mirror at the same position without discarding earlier valid decisions. The existing beam health fault remains visible. An overrun is not silently repaired by inventing a count. Raw MQTT reporting retains its independent cursor.

Normal boot also requires a known clear lane. Occupied boot inputs still feed the stuck-beam alarm. If the live task cannot be allocated, the existing foreground fallback and explicit LIVE_TASK_START_FAILED health indication remain; that fallback does not provide the normal captured-task repair guarantee.

## Gate rules requested after geometry alignment

- A first starts the HA delay (100 ms minimum). A can clear before qualification. B must be blocked when the delay is met. A B release exactly at the deadline is too early. A stopped car can remain qualified through an alarm.
- Gate allows a valid A-only approach followed by up to 100 ms clear before B if A returns during B. The Car-specific continuous hold, 250/1250 ms recovery and 100 ms B separation guard are removed.
- A held across multiple B cycles cannot count again. A fresh A during B can queue another count. A synthetic trace with A rebreaking and B clearing for 52 ms counts twice. If one vehicle produces that pattern it will overcount. This is a field risk, not a diagnosis of cars 24 or 48.
- Greg reports real gaps and one vehicle in the 28-inch zone at a time. The geometry was aligned to Gate. Different HA timers accommodate slower approaches at Car.
- Gate firmware, counting windows, OTA slots, settings, journal schema and saved data are unchanged.

## Checks and remaining field verification

Native tests cover the actual capture service, live worker and accounting mirror, including complete vehicles passing while both consumers are paused, long stops, settings snapshots, interrupted approaches, single-vehicle B splits, reverse movement, exact debounce/qualification boundaries, captured input loss, independent reporting and clock wrap. Complete paused crossings produce one count each even when the GPIOs are clear when the worker resumes. Repeated drains do not recount or replay lamps. The December 16 screen replay remains a decision comparison, not electrical proof or attendance correction.

Run python -m unittest discover -s tests and python tools/verify_modular.py. A full peer-manifest comparison remains blocked by existing documented Car/Gate release/tooling differences; this candidate does not modify Gate merely to rewrite its manifests. Capture/debounce byte parity is checked separately. An ESP32 build with licensed ElegantOTAPro and field tests are performed by Greg; no device was flashed by this investigation.

## Local build and field check

In the Car checkout only, fetch and switch to review/car-captured-repair-20261217, then build with pio run. Verify compiled FWVersion 2026.12.17.2 and target espCarCounter / 192.168.3.31 before using pio run -t flash_wifi or the existing OTA page. Do not flash the Car image to Gate.

Confirm restored totals and current storage health after reboot. Keep 950 on State/carDetectMs unless Greg explicitly changes it. For a few independently observed cars include a normal pass and a stopped pass: one red qualification, one green completion, one count. If a passage fails, immediately save /diagnostics/passages and record the video clock; the read-only RAM trace runs without enabling SD passage debug. It retains only bounded history and is lost on reboot. The pollGap50ms flag now indicates a capture-drain pause; retained edges can still make that pause fully recoverable.

WRITE_VERIFY_FAIL is a separate archive-storage fault. This candidate neither clears it nor erases flash/SD data. Review current /storageStatus and retain backups before considering any storage repair.
