#pragma once

// Both counters run the same reconnect state machine. The device supplies
// its display access, required subscriptions and count/beam snapshot.
bool prepareCounterMqttSession();
void publishCounterReconnectSnapshot();
void displayMqttStatus(bool connected);
void subscribeDeviceTopics();
void publishHeartbeatAndCounts();
void publishDeviceAlarm();
void publishDeviceDiagnostics(bool reconnecting);
