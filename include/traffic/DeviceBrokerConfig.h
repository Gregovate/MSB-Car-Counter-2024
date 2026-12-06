#pragma once
#include "MqttBrokerSettings.h"

// Keep the existing laptop's private configuration compatible.
inline MqttBrokerSettings configuredMqttBroker() {
    return {mqtt_Server, static_cast<uint16_t>(mqtt_Port), mqtt_UserName, mqtt_Password};
}
