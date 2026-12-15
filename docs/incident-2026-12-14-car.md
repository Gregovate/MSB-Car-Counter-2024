# Car counter at the December 14 opening rush

## Operating rule for Car 2026.12.14.3

A starts a vehicle's clock. B finishes the vehicle. The Car setting remains 950 ms with 50 ms debounce on each input. The Home Assistant operating settings still select the delay. For the value applied by the device, check `msb/traffic/CarCounter/State/carDetectMs`.

1. X blocks A. The first stable high starts X's clock. Once B is blocked and the elapsed time from A meets the configured delay and minimum, the arch turns red. A can clear while X still occupies B.
2. A clears and Y blocks A. Record Y's start on that second stable high, even while X is on B. Keep the arch red for X. Never add X's time to Y.
3. X clears B. Count X once on the following scan and turn green. Preserve Y's original A time through the handoff.
4. Y blocks B separately. When Y's own clock has reached the threshold with B high, turn red. Count Y and return to green on completion of that B cycle. Y needs no additional wait after X. Time to pass is diagnostic.

In the regression case Y trips A 1,400 ms before X clears B. Y blocks B 100 ms after X clears it and clears B 300 ms later. The two B releases are only 400 ms apart. Car counts twice. The [December 2025 function](https://github.com/Gregovate/MSB-Car-Counter-2024/blob/5a01aec573f2b08c6cc3f36995af3aedd42e56c9/src/main.cpp#L2889-L3077) starts the second clock after finishing X and counts once in this case. Car .2 already saved a distinct second A trip. This release retains that behavior.

## What failed in the replay

During the December 14 recording around entry 63, two distinct B cycles appear with no stable A gap visible in the dashboard data. Applying the .2 detector to the displayed changes yields one acceptance followed by `A_ALREADY_USED`. The .2 rule could discard the following vehicle even with no overflow. An icon or text change on a dashboard is downstream of polling, transport and rendering. We cannot establish the electrical timing or attribute the event to an interrupt, SD write or processor stall from this evidence.

With no stable A gap observed, Car .3 follows the 2025 loop. A still high when the loop returns to waiting starts a fresh timer. A alone cannot count. This fallback does not override a distinct second trip. Each additional count needs a separate qualified B cycle. A brief gap filtered out on B cannot separate vehicles.

| Input from the 463.1 s recording, simulated at 1 ms | Car .2 | 2025 | Car .3 |
| --- | ---: | ---: | ---: |
| Dashboard icon changes | 32 | 36 | 36 |
| Dashboard text changes | 31 | 35 | 35 |
| The two B cycles near entry 63, either trace | 1 | 2 | 2 |

These results compare software decisions. They do not establish attendance. The two display traces disagree, and neither is a raw pin log. A long vehicle or a trailer that produces multiple qualifying B cycles while A stays high can count more than once. The original level rule can also qualify a B-first movement if A then rises and B remains high through the delay. Monitor these cases in the field before treating any replay as an attendance correction.

## Implementation and verification

[CarPins and CarDetector](../include/traffic/LivePassage.h) sample GPIO33 and GPIO32 in the existing [live task](../src/services/LivePassage.cpp). Only that task decides the arch and passage phase during normal operation. Interrupt capture remains available for raw MQTT reports and diagnostics. [Foreground accounting](../src/services/VehicleDetector.cpp) processes recorded decisions in order using their original scan times. SD and journal writes remain in the foreground. The buffer holds 768 changes and decisions. If full, sampling waits for space. A gap entirely between polls can be missed. Zero reported interrupt drops does not prove all cars counted.

The tests exercise the archived function, actual Car code with mocked pins, two A trips during one B block, the separate held-A case, simultaneous transitions, clock wrap, missing interrupts, alarms, telemetry loss, and 100 vehicles with foreground accounting stalled. Run from the Car checkout.

```powershell
python -m unittest discover -s tests
python tools/verify_modular.py
```

Gate remains on its existing detector. The shared detector description for Car .2 and Gate .1 is historical for Car. The former parity test now exercises the Car input path and is pinned in the Car device manifest. The strict cross-repository verifier will report a manifest difference until the two implementations and their test contracts are reconciled. Do not copy the Car change into Gate without reviewing exit behavior.

Build Car only. Verify the running version, both beam states, the configured delay, and one increment per qualified B release. Compare against observed vehicles, especially a stopped pair. Preserve the logs and use independent observation for park clearance during validation. No timer adjustment, count correction, storage migration or recovery acknowledgement is part of this release.
