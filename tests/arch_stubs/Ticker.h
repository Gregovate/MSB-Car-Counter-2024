#pragma once
// Model timer-task dispatch separately from foreground service.
struct Ticker {
    void (*tick)() = nullptr;
    void attach_ms(unsigned, void (*callback)()) { tick = callback; }
};
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
inline void portENTER_CRITICAL(portMUX_TYPE*) {}
inline void portEXIT_CRITICAL(portMUX_TYPE*) {}
