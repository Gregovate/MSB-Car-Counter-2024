# Car and Gate Counter beam geometry

**December 17, 2026** · Greg changed the Car Counter beam geometry on this date. The Car column records the resulting installation. The Gate column records the existing installation for comparison. Use the table for dimensions. The sketch shows the layout and is not to scale.

| Measurement | Car Counter · entrance | Gate Counter · exit |
| --- | ---: | ---: |
| Beam spacing along the lane (A to B) | 28″ | 28.5″ |
| Driver side, Beam A (DS-A) | 30″ | 30″ |
| Driver side, Beam B (DS-B) | 48″ | 49″ |
| Passenger side, Beam A (PS-A) | 28.5″ | 29″ |
| Passenger side, Beam B (PS-B) | 30″ | 27.5″ |
| Lane width | 20′ 2.5″ (242.5″) | 17′ 5″ (209″) |

Heights are measured from the road at each side. DS and PS refer to the vehicle traveling from A toward B. The field notes label the passenger-side B measurement “BS-B” in both sets. This table uses PS-B to match the sketch.

![Field sketch showing driver-side and passenger-side positions for A and B, the sloping B beam and lane width](beam-geometry.webp)

## December 17 field adjustment

The crew lowered Car Counter Beam A by about 8 inches to match the Gate Counter geometry as closely as practical. They suspected the higher beam was briefly clearing and then breaking again while a single vehicle passed. The cause of these interruptions remains unconfirmed.

If both ends moved down equally, the former Beam A midpoint was roughly 37 inches above the road. This is an estimate from the reported adjustment. The table above gives the measured heights after the change.

## Checking the installation

On flat pavement, subtract the passenger-side height from the driver-side height to check the drop across the lane. The midpoint height is the average of the two endpoint heights for a straight beam.

| Calculated dimension | Car Counter | Gate Counter |
| --- | ---: | ---: |
| Beam A drop from DS to PS | 1.5″ | 1″ |
| Beam B drop from DS to PS | 18″ | 21.5″ |
| Beam A height at lane center | 29.25″ | 29.5″ |
| Beam B height at lane center | 39″ | 38.25″ |

The December 16 entrance recordings predate the Car adjustment. Use a separate dated entry for any future change so recordings can be matched to the installation in use at the time.

## December 17 firmware investigation

> **Correction after recovering Part 3 / Part 4 handoff:** The latest reported installed Car firmware was **2026.12.16.2**, not main's 2026.12.14.3. Its source is preserved at **434fd209bbd12e9396cabdab9a15720ee7026a7b** on the review history; branch **review/car-continuous-a-20261216** subsequently contains **2026.12.16.3**, reported uncompiled/unflashed in the handoff. Tests below that used main .14.3 are historical algorithm demonstrations, **not reproductions of today's installed firmware**. In particular, the held-A double-count reproduction must not be attributed to .16.2: that version requires a fresh A activation and rejects reuse.
>
> Recovered chronology: December 12 morning devices reported 26.12.07.1-review; later that day .12.1 and then .12.2 were reported installed. **December 13 was the first reported bad night after the reliable run.** Four exact successful-night dates were not recovered; do not invent them or ask Greg to reconstruct evidence already recorded in Part 3. December 14 changes cannot be the initiating cause of December 13's regression.
>
> The .16.2 detector requires continuous A qualification and an A-only fresh start. An A clear before B arrives terminates the approach; if A returns with B already occupied, Waiting cannot restart it. This is a concrete rejection path documented in the December 16 review, distinct from .14.3 held-A reuse. Prior replays already predicted counts for two field misses (81 and 87), so a policy-only explanation is incomplete. The current review candidate's diagnostic history was not reported deployed. Continue from the correct review source and the original field evidence. No threshold change, firmware rollback or new release is authorized by these historical test results alone.


Reviewed source: Car main at 4e489edb170af98dbcb6fc104a9fac5e64e261b7 (FWVersion 2026.12.14.3), Gate main at 1ac9b658959ea0007aa17d51107e715acc2f549f. This identifies reviewed source, not an independently read running-device version.

The December 17 recording was reconstructed from six verified ZIP parts, 1,234,239,948 bytes; SHA-256 9659d4901686c01f8d00823367963b879a4aff7acdb435a691a1595568fd51e9. Source video: https://drive.google.com/file/d/1rSP-92ozHPwLs7vas7F-A730B9Bx9-fD/view

### Confirmed source behavior and native reproductions

1. **First B-clear completes Car.** In Car's `CarDetector::update()` (include/traffic/LivePassage.h), BothHigh moves to Detected when B is low. The next scan returns to Waiting and accepts. LivePassage.cpp turns green on acceptance. A does not have to be clear, and a qualifying interruption inside a single vehicle is not distinguished from its rear clearing. This explains the mechanism for early green/counting; the video alone does not prove the electrical cause of a specific B-clear.

2. **Car can reuse a held A after an accepted B cycle.** Waiting tests the current A level rather than requiring a fresh trip. Using the actual unmodified production headers with 1 ms sampling, 50 ms CarPins debounce and 100 ms minimum:
   - Raw A high from 100 through 2999 ms.
   - Raw B high 300–1399 ms, low 1400–1459 ms, high 1460–2699 ms.
   - Car with 950 ms setting: TWO accepted counts (1451 and 2751 ms).
   - Gate PassagePolicy with 100 ms setting: ONE accepted count; repeated activation rejected as A_ALREADY_USED.
   This reproduces a single occupied-A passage with a 60 ms B interruption counting twice on Car. It is not a measurement of the December 17 beam waveform.

3. **Car's configured A-age threshold can reject an entire forward crossing.**
   - Raw A high 100–799 ms; B high 400–999 ms; same debounce/minimum above.
   - Car at 950 ms: ZERO counts, B_CLEAR_BEFORE_A_DELAY; observed A-to-completion 900 ms.
   - Same Car code at 500 ms: ONE count.
   - Gate policy at 100 ms: ONE count.
   Native g++ build used -std=c++17 -Wall -Wextra -Werror; all expectations passed. Threshold settings remain HA-owned; this test does not authorize blindly lowering them or adding an overlap hold.

4. **Captured evidence is not Car's counting input.** Car LivePassage.cpp pollCarPins() calls digitalRead and CarPins.read before CarDetector.update. Its servicePresentationCapture sink is empty. The foreground replays only decisions already observed by this polling worker. Gate VehicleDetector.cpp instead calls serviceBeamCapture(debounceDelay, processBeamSample). Consequently a complete beam transition occurring between Car polls can be lost to counting even if the raw IRAM capture recorded it successfully. A foreground backlog buffer cannot reconstruct an input the worker never observed. Zero capture drops does not establish zero missed Car transitions. Flash/cache stalls, OLED/display locking and a full decision buffer are possible sources of polling pauses; none is proven to have occurred at either video incident.

### What the video establishes

At about dashboard 5:10:23 PM, count changes 47 to 48 with A-to-B 828 ms and total 1111 ms while a white SUV is still crossing. Later the next vehicle produces 49. Near 5:05:25, count 23 likewise precedes full visible clearance; A-to-B 22248 ms and total 22455 ms were displayed. Those timing differences are not direct raw B pulse measurements: the completion adds detector scans and publication timing.

The firmware mechanisms above are demonstrated; exact assignment of a missing/extra count to each physical vehicle remains unresolved. Dashboard raw beam entities and accepted count publications come through different observation/publication paths. Do not promote a frozen dashboard count beside a moving car into a confirmed miss without accounting for an earlier acceptance. Earlier preliminary video-only assertions of a specific dark vehicle being missed were too strong.

### Repair constraints

Investigate/repair loss of captured transitions in Car's authoritative decision path, passage ownership through within-vehicle interruptions, and explicit rejection timing. Preserve immediate arch/OLED feedback without replaying historical lamp flashes. Test distinct following vehicles with and without sampled A gaps, single-vehicle B interruptions, short forward crossings, trailers, reverse movement, stalled sampling, flash writes, and stopped vehicles. Do not copy Car's held-A fallback into Gate or introduce an arbitrary clear delay as an untested fix.

This investigation changes documentation only. No firmware, timing settings, counts, or live devices were changed.

### Field constraint and regression isolation — December 17 follow-up

Greg confirms that vehicles start and stop, there is always a physical gap between cars, and with approximately 28 inches between beams the two-vehicle-overlap explanation does not describe this installation. Do not treat synthetic X-at-B/Y-at-A scenarios as evidence of the observed failures. A retained or repeatedly used A activation in software can be stale or fragmented input from a single vehicle; it is not proof that two cars physically occupied the detection zone.

Greg reports four consecutive days of perfect Car counts followed by deterioration. The exact four dates and their installed firmware have not yet been established in this investigation. Do not assign dates from inference.

The existing December 13 incident document records an HA-requested Car setting change from 300 to 925 ms at 19:11:31 on December 12. That changes the qualification boundary; it is a candidate contributor, not proof of a specific missed vehicle. The December 17 examples showing total pass 1111 or 22455 ms do not establish a sub-925/950 ms rejection. Verify the applied setting and individual input sequence before blaming that boundary.

Car commit 118391d635e4bea25f1be769874bd58dcbeaee0b (2026.12.14.3, December 14 local) replaced the captured-history decision input with direct GPIO polling and introduced/retained held-A reuse as its fallback. The December 12 source e43a3f27820c5096ca3083a7d09be91cb45b3d67 used servicePresentationCapture(...,liveSample) and serviceBeamCapture(...,datedSample); current .3 polls GPIO and replays already-made decisions. This is a concrete architecture change, not evidence that it initiated the earlier December 13 failure.

Repair acceptance: one count for each independently observed forward vehicle, including starts, stops, and long pauses; no extra count from within-vehicle interruptions; a genuine inter-car clear gap must survive capture, filtering, decision, and reporting. Retain timestamped captured transitions through flash/storage/OLED stalls. Do not substitute a guessed cooldown, arbitrary extra hold, overlap requirement, or blanket timer reduction for diagnosis. Preserve immediate physical arch/count feedback without replaying old lamp transitions. Gate's working detector is the comparison control, not a target for an unproven change.

Next source work must isolate the last field-accurate version/configuration, then reproduce the regression against it and prepare a focused Car candidate. Firmware and settings remain unchanged by this documentation. Passing synthetic tests does not certify 100% field accuracy; independent vehicle-to-accepted-event reconciliation is required.
