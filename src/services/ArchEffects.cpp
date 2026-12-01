#include "traffic/Firmware.h"
#include "traffic/LivePassage.h"
#include <Ticker.h>

namespace {
Ticker idleClock;
portMUX_TYPE archMux = portMUX_INITIALIZER_UNLOCKED;
bool idleEnabled = false;
unsigned long lastPassage = 0;
}

// Extracted from the production baseline; behavior fixes are separate changes.
void playPattern() {
    unsigned long currentMillis = millis();
    
    switch (currentPatternState) {
        case INITIAL_OFF:
            if (currentMillis - patternModeMillis >= 500) {
                digitalWrite(redArchPin, HIGH);
                digitalWrite(greenArchPin, HIGH);
                currentPatternState = RED_ON;
                patternModeMillis = currentMillis;
            }
            break;
        
        case RED_ON:
            if (currentMillis - patternModeMillis >= 500) {
                digitalWrite(redArchPin, LOW);
                digitalWrite(greenArchPin, HIGH);
                currentPatternState = GREEN_ON;
                patternModeMillis = currentMillis;
            }
            break;
        
        case GREEN_ON:
            if (currentMillis - patternModeMillis >= 500) {
                digitalWrite(redArchPin, HIGH);
                digitalWrite(greenArchPin, LOW);
                currentPatternState = BOTH_ON;
                patternModeMillis = currentMillis;
            }
            break;
        
        case BOTH_ON:
            if (currentMillis - patternModeMillis >= 500) {
                digitalWrite(redArchPin, LOW);
                digitalWrite(greenArchPin, LOW);
                currentPatternState = BOTH_OFF;
                patternModeMillis = currentMillis;
            }
            break;
        
        case BOTH_OFF:
            if (currentMillis - patternModeMillis >= 500) {
                digitalWrite(redArchPin, HIGH);
                digitalWrite(greenArchPin, HIGH);
                currentPatternState = RED_OFF_GREEN_ON;
                patternModeMillis = currentMillis;
            }
            break;
        
        case RED_OFF_GREEN_ON:
            if (currentMillis - patternModeMillis >= 500) {
                digitalWrite(redArchPin, HIGH);
                digitalWrite(greenArchPin, LOW);
                currentPatternState = GREEN_OFF_RED_ON;
                patternModeMillis = currentMillis;
            }
            break;
        
        case GREEN_OFF_RED_ON:
            if (currentMillis - patternModeMillis >= 500) {
                digitalWrite(redArchPin, LOW);
                digitalWrite(greenArchPin, HIGH);
                currentPatternState = INITIAL_OFF;
                patternModeMillis = currentMillis;
            }
            break;
    }
}

// Wait for any in-progress idle GPIO write before the detector takes the pins.
void stopIdleArchPattern() {
    portENTER_CRITICAL(&archMux);
    idleEnabled = false;
    currentPatternState = INITIAL_OFF;
    patternModeMillis = millis();
    portEXIT_CRITICAL(&archMux);
}

void serviceIdleArchPattern() {
    static bool started = false;
    if (!started) {
        // ESP timer task: SD writes and MQTT work in loop() cannot stretch
        // every 500 ms idle phase. This callback only touches idle state/GPIO.
        idleClock.attach_ms(10, []() {
            portENTER_CRITICAL(&archMux);
            if (idleEnabled && millis() - lastPassage >= 30000UL) playPattern();
            portEXIT_CRITICAL(&archMux);
        });
        started = true;
    }
    if(livePassagesEnabled()) return; // Live beam task owns idle arbitration.
    if (vehicleArchFeedbackActive()) {
        noCarTimer = millis();
        stopIdleArchPattern();
        return;
    }
    portENTER_CRITICAL(&archMux);
    lastPassage = noCarTimer;
    idleEnabled = true;
    portEXIT_CRITICAL(&archMux);
}

void setLiveIdleOwnership(bool occupied) {
    portENTER_CRITICAL(&archMux);
    if(occupied || !idleEnabled) {
        lastPassage=millis();patternModeMillis=lastPassage;currentPatternState=INITIAL_OFF;
    }
    idleEnabled=!occupied;
    portEXIT_CRITICAL(&archMux);
}
