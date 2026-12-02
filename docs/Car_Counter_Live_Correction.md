# Correct a live entrance by one

Car Counter firmware 26.12.01.2 accepts a relative daily correction from Home Assistant. Use this for a vehicle already inside when the entrance total reset and counted later at the exit. It adds one to the live entrance baseline and publishes the resulting retained EnterTotal. It preserves official attendance, the season total, hourly buckets and passage logs.

In Developer Tools → Actions, select YAML mode and run this once per intended adjustment.

```yaml
action: mqtt.publish
data:
  topic: msb/traffic/CarCounter/Config/countCorrection
  payload: "{{ now().strftime('%Y%m%d%H%M%S') }},dailyAdd,1"
  qos: 1
  retain: false
```

The ESP32 drains captured passages before adding to its own total. Its RTC must agree with Home Assistant local time. The existing correction journal rejects repeated delivery of the same timestamp, including after a reboot. Running the action again creates a new timestamp and can add another car. Verify EnterTotal and Gate’s InParkCars before considering another adjustment.

On 26.12.01.1 only absolute daily corrections are supported. Pause entrance traffic, allow pending passages to finish and confirm EnterTotal at the device before setting an absolute daily total during a show.
