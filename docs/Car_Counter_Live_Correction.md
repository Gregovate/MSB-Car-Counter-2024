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

## Passage reporting in 26.12.01.3

On December 1 Greg observed up to 15 seconds before the entrance count updated on 26.12.01.2. On an accepted passage Car now sends the retained EnterTotal after settling the local count and before its flash checkpoint. A failed socket write is eligible for retry after 250 ms when the foreground is running and MQTT is connected. The retry uses the current total so a reset or later car supersedes the failed value. The regular heartbeat also republishes the current total. A loss of power between publication and checkpoint can expose an increment the device has not yet saved.

For a field check, compare the green arch with receipt of Cars/EnterTotal in MQTT Explorer, then compare that receipt with Gate's Cars/InParkCars and the dashboard. Two successive passages with MQTT connected should produce two distinct entrance increments.
