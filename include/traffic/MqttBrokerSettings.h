#pragma once
#include <stdint.h>

struct MqttBrokerSettings {
    const char* server;
    uint16_t port;
    const char* username;
    const char* password;
};
