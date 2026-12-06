#pragma once
#include "RuntimeState.h"

// Service interface; definitions are compiled once in src/services.
void setup_wifi();
void MQTTreconnect();
void checkWiFiConnection();
void configureWifiAccessPoints();

void configureAdditionalWifiAccessPoints();

void publishFirmwareVersion();
void publishWifiTelemetry();
void subscribeCounterSettings();
void publishReconnectNetworkDiagnostics();
