#pragma once
#include <stddef.h>

// Fits the existing 1024-byte MQTT buffer including topic and protocol header.
constexpr size_t counterStatusCapacity = 960;
bool formatCounterStatus(char* out, size_t size, bool forMqtt);
