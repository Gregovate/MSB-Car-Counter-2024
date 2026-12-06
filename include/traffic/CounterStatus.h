#pragma once
#include <stddef.h>

// Fits the existing 768-byte MQTT buffer including topic and protocol header.
constexpr size_t counterStatusCapacity = 710;
bool formatCounterStatus(char* out, size_t size, bool forMqtt);
